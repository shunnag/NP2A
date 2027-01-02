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
/// New frames use a shared texture when possible. Each submitted draw
/// reserves its pixels until the GPU completes. The picture is letterboxed with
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

    /// What the renderer did on the display refreshes it was driven by, for
    /// reports. The view (or a self-test's layer) asks for one draw per
    /// display refresh; a refresh draws only when there is something new.
    public struct Statistics: Sendable, Codable, Equatable {
        /// Display refreshes the renderer was asked to draw for.
        public var ticks = 0
        /// Refreshes needing no new picture, redraw or retry.
        public var idleTicks = 0
        /// New frames acquired for presentation, including shared frames.
        public var uploads = 0
        /// Frames acquired from the store's buffer without a texture copy.
        public var sharedFrames = 0
        /// RGB565 frames expanded and, if needed, interleaved on Metal.
        public var rgb565Frames = 0
        /// Published frames that the next one replaced before a refresh
        /// could upload them (never shown).
        public var framesNotShown = 0
        /// Pictures encoded and handed to the drawable for presentation.
        public var draws = 0
        /// First nonzero presentation time on the current window surface.
        /// Clears, offscreen rendering and detached layers do not count.
        public var firstWindowPresentationTime: CFTimeInterval?
        /// Same-picture submissions following a skipped window drawable.
        public var windowRetries = 0
        /// Refreshes with something new that could not draw because three
        /// earlier draws were still on the GPU.
        public var droppedBusy = 0
        /// Refreshes with something new that could not draw because no
        /// drawable or render pass was available.
        public var droppedNoDrawable = 0

        /// Refreshes that had something new but drew nothing.
        public var droppedPresents: Int { droppedBusy + droppedNoDrawable }
    }

    public private(set) var statistics = Statistics()
    /// Pictures presented (statistics.draws).
    public var drawCount: Int { statistics.draws }
    /// Frame uploads (statistics.uploads).
    public var uploadCount: Int { statistics.uploads }

    static let pixelFormat = MTLPixelFormat.bgra8Unorm

    private let queue: any MTLCommandQueue
    private let pipeline: any MTLRenderPipelineState
    private let nearestSampler: any MTLSamplerState
    private let linearSampler: any MTLSamplerState
    private var copyPool: MetalFramePool
    private var rgbPool: MetalFramePool
    private let rgbPipeline: (any MTLComputePipelineState)?
    private var currentFrame: MetalFrame?
    private var currentTexture: (any MTLTexture)? { currentFrame?.texture }
    private var lastSequence: UInt64 = 0
    private var timedRender: UInt64 = 0
    private static let traceVisibility = ProcessInfo.processInfo.environment["NP2A_RS_WINDOW_STATE"] == "1"
    private var needsRedraw = true
    private var windowPresentation = WindowPresentation()
    private var lastDrawableSize = CGSize.zero
    private let inFlight = DispatchSemaphore(value: 3)

    public convenience init(frameStore: FrameStore, device: (any MTLDevice)? = nil) throws {
        guard let device = device ?? MTLCreateSystemDefaultDevice() else { throw Failure.noDevice }
        try self.init(frameStore: frameStore, device: device, shareFrames: device.hasUnifiedMemory)
    }

    init(frameStore: FrameStore, device: any MTLDevice, shareFrames: Bool) throws {
        guard let queue = device.makeCommandQueue() else { throw Failure.resourceCreation }
        self.device = device
        self.queue = queue
        self.frameStore = frameStore
        copyPool = MetalFramePool(device: device, linear: false)
        rgbPool = MetalFramePool(device: device, linear: false, writableByGPU: true)

        let library: any MTLLibrary
        do {
            library = try device.makeLibrary(source: Self.shaderSource, options: nil)
        } catch {
            throw Failure.shaderCompilation(String(describing: error))
        }
        if let unpack = library.makeFunction(name: "np2a_expand_565") {
            rgbPipeline = try? device.makeComputePipelineState(function: unpack)
        } else {
            rgbPipeline = nil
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
        if shareFrames && device.hasUnifiedMemory {
            frameStore.enableSharing(MetalFramePool(device: device, linear: true))
        }
    }

    public var info: Info {
        Info(deviceName: device.name, pixelFormat: "bgra8Unorm (sRGB, SDR)",
             filter: filter.rawValue, aspect: aspect.rawValue)
    }

    /// Display refreshes per second the view is asked to draw at (at most
    /// the display's rate).
    public static let preferredFramesPerSecond = 120

    func resetWindowPresentation() {
        windowPresentation.reset()
        statistics.firstWindowPresentationTime = nil
        needsRedraw = true
    }

    /// Prepares a view for this renderer and makes the renderer its delegate.
    public func configure(_ view: MTKView) {
        configure(view, automaticRefresh: true)
    }

    /// A view with its own display link calls MTKView.draw() explicitly.
    func configure(_ view: MTKView, automaticRefresh: Bool) {
        view.device = device
        view.colorPixelFormat = Self.pixelFormat
        view.framebufferOnly = true
        view.clearColor = clearColor
        view.preferredFramesPerSecond = Self.preferredFramesPerSecond
        view.enableSetNeedsDisplay = false
        view.isPaused = !automaticRefresh
        view.autoResizeDrawable = true
        if let layer = view.layer as? CAMetalLayer {
            Self.configureLayer(layer)
        }
        view.delegate = self
        resetWindowPresentation()
    }

    /// Prepares a stand-alone layer the way configure(_:) prepares a view's,
    /// for draw(to:) (self-tests without a window).
    public func configure(_ layer: CAMetalLayer, drawableSize: CGSize) {
        layer.device = device
        layer.pixelFormat = Self.pixelFormat
        layer.framebufferOnly = true
        Self.configureLayer(layer)
        layer.drawableSize = drawableSize
    }

    private static func configureLayer(_ layer: CAMetalLayer) {
        layer.colorspace = CGColorSpace(name: CGColorSpace.sRGB)
        layer.wantsExtendedDynamicRangeContent = false
        layer.maximumDrawableCount = 3
    }

    // MARK: Upload

    /// Acquires the store's frame if it is newer than the last one. Returns
    /// true when the requested frame is ready. If an upload fails, the
    /// window can keep its previous image but a capture must not reuse it.
    @discardableResult
    func uploadIfNeeded(presenting: Bool = false) -> Bool {
        if let source = frameStore.packedFrame(newerThan: lastSequence, presenting: presenting),
           expand(source.frame, interleaved: source.interleaved) {
            statistics.rgb565Frames += 1
            uploaded(source.sequence)
            return true
        }
        let updated = frameStore.withStoredFrame(newerThan: lastSequence, presenting: presenting) { frame, shared in
            if let shared, shared.texture.device === device {
                currentFrame = shared
                statistics.sharedFrames += 1
            } else {
                // Frames published before attachment, incompatible row
                // strides and other devices use the regular texture path.
                guard let copy = copyPool.writable(width: frame.width, height: frame.height) else { return false }
                copy.texture.replace(region: MTLRegionMake2D(0, 0, frame.width, frame.height), mipmapLevel: 0,
                                     withBytes: frame.pixels.baseAddress!, bytesPerRow: frame.bytesPerRow)
                currentFrame = copy
            }
            uploaded(frame.sequence, renderID: frame.renderID)
            return true
        }
        return updated ?? (currentTexture != nil)
    }

    private func uploaded(_ sequence: UInt64, renderID: UInt64 = 0) {
        timedRender = renderID
        if lastSequence != 0, sequence > lastSequence, sequence - lastSequence > 1 {
            statistics.framesNotShown += Int(sequence - lastSequence - 1)
        }
        lastSequence = sequence
        statistics.uploads += 1
        needsRedraw = true
    }

    /// Expand once per changed source, on the render queue. The subsequent
    /// render pass can use the same sampler and filters as a BGRX desktop.
    private func expand(_ source: MetalFrame, interleaved: Bool) -> Bool {
        let texture = source.texture
        guard texture.device === device, let pipeline = rgbPipeline,
              let output = rgbPool.writable(width: texture.width, height: texture.height),
              let command = queue.makeCommandBuffer(),
              let encoder = command.makeComputeCommandEncoder() else { return false }
        command.label = "NP2A RGB565"
        encoder.setComputePipelineState(pipeline)
        encoder.setTexture(texture, index: 0)
        encoder.setTexture(output.texture, index: 1)
        var sli = UInt32(interleaved ? 1 : 0)
        encoder.setBytes(&sli, length: MemoryLayout<UInt32>.size, index: 0)
        let width = pipeline.threadExecutionWidth
        let height = min(8, pipeline.maxTotalThreadsPerThreadgroup / width)
        encoder.dispatchThreadgroups(MTLSize(width: (texture.width + width - 1) / width,
                                             height: (texture.height + height - 1) / height, depth: 1),
                                     threadsPerThreadgroup: MTLSize(width: width, height: height, depth: 1))
        encoder.endEncoding()
        // The pool checks Swift reference uniqueness, so keep both slots
        // pinned until the queued compute pass has consumed them.
        command.addCompletedHandler { [source, output] _ in
            withExtendedLifetime((source, output)) {}
        }
        command.commit()
        currentFrame = output
        return true
    }

    // MARK: Encoding

    private struct Uniforms {
        var sourceSize: SIMD2<Float>
        var prescale: SIMD2<Float>
        var mode: Int32
        var pad: Int32 = 0
    }

    /// The same rectangle drives presentation and seamless mouse tracking.
    func viewport(in targetSize: CGSize) -> CGRect {
        guard let texture = currentTexture else { return .zero }
        let content = ScreenGeometry.displaySize(width: texture.width, height: texture.height, aspect: aspect)
        return integerScaling
            ? ScreenGeometry.fit(content, in: targetSize, integerScale: true).integral
            : ScreenGeometry.pixelFit(content, in: targetSize)
    }

    /// Start the pass before acquiring a pending picture. A missing
    /// attachment or encoder must leave the picture for the next refresh.
    private func beginPass(_ pass: MTLRenderPassDescriptor,
                           commandBuffer: any MTLCommandBuffer) -> (any MTLRenderCommandEncoder)? {
        guard pass.colorAttachments[0].texture != nil else { return nil }
        pass.colorAttachments[0].loadAction = .clear
        pass.colorAttachments[0].storeAction = .store
        pass.colorAttachments[0].clearColor = clearColor
        return commandBuffer.makeRenderCommandEncoder(descriptor: pass)
    }

    private func encode(into encoder: any MTLRenderCommandEncoder, targetSize: CGSize) -> Bool {
        defer { encoder.endEncoding() }
        guard let texture = currentTexture else { return false }
        let rect = viewport(in: targetSize)
        guard rect.width >= 1, rect.height >= 1 else { return false }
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
        return true
    }

    // MARK: Offscreen rendering

    /// Draw the acquired frame without a drawable or a CPU readback. Keep
    /// the source on the main actor until the GPU has finished using it.
    func renderOffscreen(into target: any MTLTexture) -> (any MTLCommandBuffer)? {
        guard let command = queue.makeCommandBuffer() else { return nil }
        let pass = MTLRenderPassDescriptor()
        pass.colorAttachments[0].texture = target
        let size = CGSize(width: target.width, height: target.height)
        guard let encoder = beginPass(pass, commandBuffer: command),
              encode(into: encoder, targetSize: size) else { return nil }
        command.commit()
        command.waitUntilCompleted()
        return command.status == .completed ? command : nil
    }

    /// Renders the current frame into an image of the given pixel size (the
    /// same pipeline as on screen) and reads it back from the GPU.
    public func renderImage(pixelSize: CGSize) -> CGImage? {
        guard let (width, height) = targetDimensions(pixelSize), uploadIfNeeded() else { return nil }
        return readImage(width: width, height: height)
    }

    private func targetDimensions(_ size: CGSize) -> (Int, Int)? {
        guard let width = Int(exactly: size.width.rounded()),
              let height = Int(exactly: size.height.rounded()),
              copyPool.supports(width: width, height: height) else { return nil }
        return (width, height)
    }

    private func readImage(width: Int, height: Int) -> CGImage? {
        let descriptor = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: Self.pixelFormat, width: width, height: height, mipmapped: false)
        descriptor.usage = [.renderTarget, .shaderRead]
        descriptor.storageMode = .shared
        guard let target = device.makeTexture(descriptor: descriptor),
              renderOffscreen(into: target) != nil else { return nil }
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
        // A mode switch can publish a different size while we capture.
        // Determine the dimensions and draw from the same acquired frame.
        guard uploadIfNeeded(), let texture = currentTexture else { return nil }
        let size = ScreenGeometry.displaySize(width: texture.width, height: texture.height, aspect: aspect)
        guard let (width, height) = targetDimensions(size) else { return nil }
        return readImage(width: width, height: height)
    }

    // MARK: Shader

    static let shaderSource = """
    #include <metal_stdlib>
    using namespace metal;

    kernel void np2a_expand_565(texture2d<ushort, access::read> src [[texture(0)]],
                                texture2d<float, access::write> dst [[texture(1)]],
                                constant uint &sli [[buffer(0)]],
                                uint2 pos [[thread_position_in_grid]]) {
        if (pos.x >= src.get_width() || pos.y >= src.get_height()) return;
        uint y = pos.y;
        if (sli) y = (y >> 1) + (y & 1) * ((src.get_height() + 1) >> 1);
        uint v = src.read(uint2(pos.x, y)).r;
        uint3 rgb = uint3(v >> 11, (v >> 5) & 63, v & 31);
        rgb = (rgb << uint3(3, 2, 3)) | (rgb >> uint3(2, 4, 2));
        dst.write(float4(float3(rgb) / 255.0f, 1.0f), pos);
    }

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
        drawRefresh(drawableSize: view.drawableSize, window: view.window != nil, view: view) {
            guard let pass = view.currentRenderPassDescriptor, let drawable = view.currentDrawable else { return nil }
            return (pass, drawable)
        }
    }
}

extension MetalScreenRenderer {
    /// Draws for one display refresh into a stand-alone layer prepared with
    /// configure(_:drawableSize:): the same steps as for the on-screen view
    /// (upload a newer frame, draw only when something changed, at most
    /// three draws on the GPU, present). For self-tests without a window.
    public func draw(to layer: CAMetalLayer) {
        drawRefresh(drawableSize: layer.drawableSize, window: false) {
            guard let drawable = layer.nextDrawable() else { return nil }
            let pass = MTLRenderPassDescriptor()
            pass.colorAttachments[0].texture = drawable.texture
            return (pass, drawable)
        }
    }

    /// Waits until no draw is on the GPU (for tests).
    func waitForDraws() {
        for _ in 0..<3 { inFlight.wait() }
        for _ in 0..<3 { inFlight.signal() }
    }

    // Only enabled for timed RS-GPU flips. The self-test's detached
    // layer has no screen. Its GPU completion can never prove display.
    private static func observe(_ id: UInt64, window: Bool, view: MTKView?,
                                command: any MTLCommandBuffer, drawable: any MTLDrawable) {
        var state = ""
        #if os(macOS)
        // Sample only a timed first submission. Occlusion at queue time
        // cannot establish whether this particular picture was displayed.
        if window, traceVisibility, let host = view?.window {
            state = host.occlusionState.contains(.visible) ? " visible=1" : " visible=0"
        }
        #endif
        let queued = DispatchTime.now().uptimeNanoseconds
        writeTiming("queue=\(id) ns=\(queued) window=\(window ? 1 : 0)\(state)")
        command.addCompletedHandler { buffer in
            let ended = buffer.status == .completed ? DispatchTime.now().uptimeNanoseconds : 0
            writeTiming("complete=\(id) ns=\(ended)")
        }
        if window {
            drawable.addPresentedHandler { shown in
                let time = displayNanoseconds(shown.presentedTime)
                writeTiming("presented=\(id) ns=\(time)")
            }
        }
    }

    private nonisolated static func displayNanoseconds(_ seconds: CFTimeInterval) -> UInt64 {
        let ns = seconds * 1_000_000_000
        return ns > 0 && ns < Double(UInt64.max) ? UInt64(ns) : 0
    }

    // Opt-in black-page diagnostics include desktop blits and redraws.
    // Identify the texture being drawn, even if a newer publication is
    // waiting in the store. A clear without a source is unknown, not black.
    private static func observeWindow(_ drawable: any MTLDrawable, draw: UInt64, source: UInt64) {
        FileHandle.standardError.write(Data("RS-Window draw=\(draw) source=\(source)\n".utf8))
        drawable.addPresentedHandler { shown in
            let time = displayNanoseconds(shown.presentedTime)
            FileHandle.standardError.write(Data("RS-Window presented=\(draw) ns=\(time)\n".utf8))
        }
    }

    private nonisolated static func writeTiming(_ event: String) {
        FileHandle.standardError.write(Data("RS-Metal \(event)\n".utf8))
    }

    // An animation can end on a skipped drawable, even after a successful
    // presentation. Only the most recent submission can need another try.
    // Use display refreshes for backoff, so a paused view does no work.
    struct WindowPresentation {
        struct Submission: Sendable {
            fileprivate let generation: UInt64
            fileprivate let number: UInt64
            let awaitingFirstTime: Bool
        }

        private var generation: UInt64 = 0
        private var number: UInt64 = 0
        private var retries = 0
        private var retryTick: Int?
        private(set) var firstTime: CFTimeInterval?

        mutating func reset() {
            generation &+= 1
            retries = 0
            retryTick = nil
            firstTime = nil
        }

        func retryDue(at tick: Int) -> Bool {
            guard let retryTick else { return false }
            return tick >= retryTick
        }

        mutating func submit(retry: Bool) -> Submission {
            number &+= 1
            retries = retry ? retries + 1 : 0
            retryTick = nil
            return Submission(generation: generation, number: number, awaitingFirstTime: firstTime == nil)
        }

        mutating func presented(_ submission: Submission, time: CFTimeInterval, at tick: Int) {
            guard submission.generation == generation else { return }
            if time > 0 {
                if firstTime == nil { firstTime = time }
            } else if submission.number == number && retries < 7 {
                // Wait 1, 2, 4, ... 64 ticks. Limit the work on a permanently
                // obscured surface. A visibility change starts a new series.
                retryTick = tick + (1 << retries)
            }
        }
    }

    private func observePicture(_ drawable: any MTLDrawable, submission: WindowPresentation.Submission) {
        drawable.addPresentedHandler { [weak self] shown in
            let time = shown.presentedTime
            // After the first presentation, successful frames need no task.
            guard submission.awaitingFirstTime || time == 0 else { return }
            Task { @MainActor [weak self] in
                guard let self else { return }
                self.windowPresentation.presented(submission, time: time, at: self.statistics.ticks)
                self.statistics.firstWindowPresentationTime = self.windowPresentation.firstTime
            }
        }
    }

    /// One display refresh. acquire returns the render pass and drawable to
    /// present, or nil when there is no drawable.
    func drawRefresh(drawableSize: CGSize, window: Bool, view: MTKView? = nil,
                     acquire: () -> (MTLRenderPassDescriptor, any MTLDrawable)?) {
        statistics.ticks += 1
        if drawableSize != lastDrawableSize {
            lastDrawableSize = drawableSize
            needsRedraw = true
        }
        let retry = window && windowPresentation.retryDue(at: statistics.ticks)
        guard needsRedraw || retry || frameStore.sequence != lastSequence else {
            statistics.idleTicks += 1
            return
        }
        guard inFlight.wait(timeout: .now()) == .success else {
            statistics.droppedBusy += 1
            return
        }
        guard drawableSize.width >= 1, drawableSize.height >= 1, targetDimensions(drawableSize) != nil,
              let (pass, drawable) = acquire(), let commandBuffer = queue.makeCommandBuffer(),
              let encoder = beginPass(pass, commandBuffer: commandBuffer) else {
            inFlight.signal()
            statistics.droppedNoDrawable += 1
            return
        }
        // A busy GPU or a missing drawable must not consume the next
        // publication. Pick the frame only when this refresh can submit it.
        uploadIfNeeded(presenting: true)
        let drew = encode(into: encoder, targetSize: drawableSize)
        let semaphore = inFlight
        commandBuffer.addCompletedHandler { [currentFrame] _ in
            withExtendedLifetime(currentFrame) { _ = semaphore.signal() }
        }
        if window {
            // An upload, a resize or an explicit redraw supersedes a retry.
            let repeating = retry && !needsRedraw
            let submission = windowPresentation.submit(retry: repeating)
            if frameStore.traceBlack {
                Self.observeWindow(drawable, draw: submission.number, source: drew ? lastSequence : 0)
            }
            if drew {
                if repeating { statistics.windowRetries += 1 }
                observePicture(drawable, submission: submission)
            }
        }
        if drew && timedRender != 0 {
            // A resize, idle tick or filter change can draw the same texture
            // again. Observe only the first submission for this source.
            Self.observe(timedRender, window: window, view: view, command: commandBuffer, drawable: drawable)
            timedRender = 0
        }
        commandBuffer.present(drawable)
        commandBuffer.commit()
        needsRedraw = false
        statistics.draws += 1
    }
}
