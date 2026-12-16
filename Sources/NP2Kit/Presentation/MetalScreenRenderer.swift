//
// MetalScreenRenderer.swift: draws the emulated screen with Metal.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CoreGraphics
import Foundation
import Metal
import MetalKit
import QuartzCore

/// Draws the latest frame of a FrameStore into an MTKView (or an offscreen
/// texture).
///
/// The frame is uploaded only when the store has a newer one (sequence
/// numbers), into one of three textures used in rotation, so the GPU never
/// reads a texture that is being written. The picture is letterboxed with
/// the selected aspect and filtered with nearest, bilinear or
/// sharp-bilinear sampling in a small runtime-compiled shader. Colours are
/// passed through unchanged into an 8-bit sRGB-tagged drawable (no EDR).
@MainActor
public final class MetalScreenRenderer: NSObject {
    public enum Failure: Error, Sendable {
        case noDevice
        case shaderCompilation(String)
        case resourceCreation
    }

    /// Information for reports.
    public struct Info: Sendable, Codable, Equatable {
        public var deviceName: String
        public var pixelFormat: String
        public var filter: String
        public var aspect: String
    }

    public let device: any MTLDevice
    public let frameStore: FrameStore
    public var filter: ScreenFilter = .sharpBilinear { didSet { needsRedraw = true } }
    public var aspect: AspectMode = .squarePixels { didSet { needsRedraw = true } }
    /// Scale by whole numbers only (when the picture fits at least once).
    public var integerScaling = false { didSet { needsRedraw = true } }
    /// Colour of the letterbox bars.
    public var clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 1) { didSet { needsRedraw = true } }

    /// Frames drawn into the view.
    public private(set) var drawCount = 0
    /// Frame uploads.
    public private(set) var uploadCount = 0

    static let pixelFormat = MTLPixelFormat.bgra8Unorm

    private let queue: any MTLCommandQueue
    private let pipeline: any MTLRenderPipelineState
    private let nearestSampler: any MTLSamplerState
    private let linearSampler: any MTLSamplerState
    private var textures: [any MTLTexture] = []
    private var textureIndex = 0
    private var currentTexture: (any MTLTexture)?
    private var frameSize = (width: 0, height: 0)
    private var lastSequence: UInt64 = 0
    private var needsRedraw = true
    private var lastDrawableSize = CGSize.zero
    private let inFlight = DispatchSemaphore(value: 3)

    public init(frameStore: FrameStore, device: (any MTLDevice)? = nil) throws {
        guard let device = device ?? MTLCreateSystemDefaultDevice() else { throw Failure.noDevice }
        guard let queue = device.makeCommandQueue() else { throw Failure.resourceCreation }
        self.device = device
        self.queue = queue
        self.frameStore = frameStore

        let library: any MTLLibrary
        do {
            library = try device.makeLibrary(source: Self.shaderSource, options: nil)
        } catch {
            throw Failure.shaderCompilation(String(describing: error))
        }
        let descriptor = MTLRenderPipelineDescriptor()
        descriptor.label = "NP2A screen"
        descriptor.vertexFunction = library.makeFunction(name: "np2a_screen_vertex")
        descriptor.fragmentFunction = library.makeFunction(name: "np2a_screen_fragment")
        descriptor.colorAttachments[0].pixelFormat = Self.pixelFormat
        do {
            pipeline = try device.makeRenderPipelineState(descriptor: descriptor)
        } catch {
            throw Failure.shaderCompilation(String(describing: error))
        }
        let samplerDescriptor = MTLSamplerDescriptor()
        samplerDescriptor.sAddressMode = .clampToEdge
        samplerDescriptor.tAddressMode = .clampToEdge
        samplerDescriptor.minFilter = .nearest
        samplerDescriptor.magFilter = .nearest
        guard let nearest = device.makeSamplerState(descriptor: samplerDescriptor) else { throw Failure.resourceCreation }
        samplerDescriptor.minFilter = .linear
        samplerDescriptor.magFilter = .linear
        guard let linear = device.makeSamplerState(descriptor: samplerDescriptor) else { throw Failure.resourceCreation }
        nearestSampler = nearest
        linearSampler = linear
        super.init()
    }

    public var info: Info {
        Info(deviceName: device.name, pixelFormat: "bgra8Unorm (sRGB, SDR)",
             filter: filter.rawValue, aspect: aspect.rawValue)
    }

    /// Prepares a view for this renderer and makes the renderer its delegate.
    public func configure(_ view: MTKView) {
        view.device = device
        view.colorPixelFormat = Self.pixelFormat
        view.framebufferOnly = true
        view.clearColor = clearColor
        view.preferredFramesPerSecond = 120
        view.enableSetNeedsDisplay = false
        view.isPaused = false
        view.autoResizeDrawable = true
        if let layer = view.layer as? CAMetalLayer {
            layer.colorspace = CGColorSpace(name: CGColorSpace.sRGB)
            layer.wantsExtendedDynamicRangeContent = false
            layer.maximumDrawableCount = 3
        }
        view.delegate = self
    }

    // MARK: Upload

    /// Uploads the store's frame if it is newer than the last one. Returns
    /// true when there is a texture to draw.
    @discardableResult
    func uploadIfNeeded() -> Bool {
        frameStore.withFrame(newerThan: lastSequence) { frame in
            if frameSize.width != frame.width || frameSize.height != frame.height || textures.isEmpty {
                makeTextures(width: frame.width, height: frame.height)
            }
            guard !textures.isEmpty else { return }
            textureIndex = (textureIndex + 1) % textures.count
            let texture = textures[textureIndex]
            texture.replace(region: MTLRegionMake2D(0, 0, frame.width, frame.height), mipmapLevel: 0,
                            withBytes: frame.pixels.baseAddress!, bytesPerRow: frame.bytesPerRow)
            currentTexture = texture
            lastSequence = frame.sequence
            uploadCount += 1
            needsRedraw = true
        }
        return currentTexture != nil
    }

    private func makeTextures(width: Int, height: Int) {
        let descriptor = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: .bgra8Unorm, width: width, height: height, mipmapped: false)
        descriptor.usage = .shaderRead
        descriptor.storageMode = .shared
        textures = (0..<3).compactMap { _ in device.makeTexture(descriptor: descriptor) }
        textureIndex = 0
        frameSize = (width, height)
        currentTexture = nil
    }

    // MARK: Encoding

    private struct Uniforms {
        var sourceSize: SIMD2<Float>
        var prescale: SIMD2<Float>
        var mode: Int32
        var pad: Int32 = 0
    }

    /// Encodes the picture into a render pass whose target is targetSize
    /// pixels.
    private func encode(into pass: MTLRenderPassDescriptor, targetSize: CGSize, commandBuffer: any MTLCommandBuffer) {
        pass.colorAttachments[0].loadAction = .clear
        pass.colorAttachments[0].storeAction = .store
        pass.colorAttachments[0].clearColor = clearColor
        guard let encoder = commandBuffer.makeRenderCommandEncoder(descriptor: pass) else { return }
        defer { encoder.endEncoding() }
        guard let texture = currentTexture else { return }
        let content = ScreenGeometry.displaySize(width: texture.width, height: texture.height, aspect: aspect)
        let rect = integerScaling
            ? ScreenGeometry.fit(content, in: targetSize, integerScale: true).integral
            : ScreenGeometry.pixelFit(content, in: targetSize)
        guard rect.width >= 1, rect.height >= 1 else { return }
        encoder.setViewport(MTLViewport(originX: rect.minX, originY: rect.minY,
                                        width: rect.width, height: rect.height, znear: 0, zfar: 1))
        var uniforms = Uniforms(
            sourceSize: SIMD2(Float(texture.width), Float(texture.height)),
            prescale: SIMD2(Float(ScreenGeometry.sharpPrescale(source: texture.width, destination: rect.width)),
                            Float(ScreenGeometry.sharpPrescale(source: texture.height, destination: rect.height))),
            mode: filter == .sharpBilinear ? 1 : 0)
        encoder.setRenderPipelineState(pipeline)
        encoder.setFragmentTexture(texture, index: 0)
        encoder.setFragmentSamplerState(filter == .nearest ? nearestSampler : linearSampler, index: 0)
        encoder.setFragmentBytes(&uniforms, length: MemoryLayout<Uniforms>.stride, index: 0)
        encoder.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4)
    }

    // MARK: Offscreen rendering

    /// Renders the current frame into an image of the given pixel size (the
    /// same pipeline as on screen) and reads it back from the GPU.
    public func renderImage(pixelSize: CGSize) -> CGImage? {
        uploadIfNeeded()
        let width = Int(pixelSize.width.rounded())
        let height = Int(pixelSize.height.rounded())
        guard width > 0, height > 0 else { return nil }
        let descriptor = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: Self.pixelFormat, width: width, height: height, mipmapped: false)
        descriptor.usage = [.renderTarget, .shaderRead]
        descriptor.storageMode = .shared
        guard let target = device.makeTexture(descriptor: descriptor),
              let commandBuffer = queue.makeCommandBuffer() else { return nil }
        let pass = MTLRenderPassDescriptor()
        pass.colorAttachments[0].texture = target
        encode(into: pass, targetSize: CGSize(width: width, height: height), commandBuffer: commandBuffer)
        commandBuffer.commit()
        commandBuffer.waitUntilCompleted()
        guard commandBuffer.status == .completed else { return nil }
        var bytes = [UInt8](repeating: 0, count: width * height * 4)
        bytes.withUnsafeMutableBytes { raw in
            target.getBytes(raw.baseAddress!, bytesPerRow: width * 4,
                            from: MTLRegionMake2D(0, 0, width, height), mipmapLevel: 0)
        }
        return FrameImage.makeImage(width: width, height: height, bytesPerRow: width * 4, data: Data(bytes))
    }

    /// The picture at its display size (scale 1, current aspect and filter),
    /// for screenshots and the pasteboard.
    public func screenshot() -> CGImage? {
        uploadIfNeeded()
        guard let texture = currentTexture else { return nil }
        let size = ScreenGeometry.displaySize(width: texture.width, height: texture.height, aspect: aspect)
        return renderImage(pixelSize: size)
    }

    // MARK: Shader

    static let shaderSource = """
    #include <metal_stdlib>
    using namespace metal;

    struct VertexOut {
        float4 position [[position]];
        float2 uv;
    };

    vertex VertexOut np2a_screen_vertex(uint vid [[vertex_id]]) {
        // Triangle strip covering the viewport.
        float2 p = float2((vid & 1) ? 1.0 : -1.0, (vid & 2) ? -1.0 : 1.0);
        VertexOut out;
        out.position = float4(p, 0.0, 1.0);
        out.uv = float2((vid & 1) ? 1.0 : 0.0, (vid & 2) ? 1.0 : 0.0);
        return out;
    }

    struct Uniforms {
        float2 sourceSize;
        float2 prescale;
        int mode;
        int pad;
    };

    fragment float4 np2a_screen_fragment(VertexOut in [[stage_in]],
                                         texture2d<float> tex [[texture(0)]],
                                         sampler smp [[sampler(0)]],
                                         constant Uniforms &u [[buffer(0)]]) {
        float2 uv = in.uv;
        if (u.mode == 1) {
            // Sharp bilinear: inside each source texel, hold the texel's
            // colour except for a band at its edges whose width matches one
            // destination pixel of the integer-prescaled image, and blend
            // linearly across that band.
            float2 texel = uv * u.sourceSize;
            float2 base = floor(texel);
            float2 offset = texel - base - 0.5;
            float2 halfBand = 0.5 - 0.5 / u.prescale;
            float2 adjusted = (offset - clamp(offset, -halfBand, halfBand)) * u.prescale + 0.5;
            uv = (base + adjusted) / u.sourceSize;
        }
        float3 rgb = tex.sample(smp, uv).rgb;
        return float4(rgb, 1.0);
    }
    """
}

extension MetalScreenRenderer: MTKViewDelegate {
    public nonisolated func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {
        MainActor.assumeIsolated {
            needsRedraw = true
        }
    }

    public nonisolated func draw(in view: MTKView) {
        MainActor.assumeIsolated {
            drawFrame(in: view)
        }
    }

    private func drawFrame(in view: MTKView) {
        uploadIfNeeded()
        if view.drawableSize != lastDrawableSize {
            lastDrawableSize = view.drawableSize
            needsRedraw = true
        }
        guard needsRedraw else { return }
        guard inFlight.wait(timeout: .now()) == .success else { return }
        guard let pass = view.currentRenderPassDescriptor,
              let drawable = view.currentDrawable,
              let commandBuffer = queue.makeCommandBuffer() else {
            inFlight.signal()
            return
        }
        let semaphore = inFlight
        commandBuffer.addCompletedHandler { _ in semaphore.signal() }
        encode(into: pass, targetSize: view.drawableSize, commandBuffer: commandBuffer)
        commandBuffer.present(drawable)
        commandBuffer.commit()
        needsRedraw = false
        drawCount += 1
    }
}
