//
// MetalFrame.swift: reusable textures for completed emulator frames.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Metal

/// Metal textures and buffers lack Sendable conformance. Their references
/// are immutable here. Each pool serializes publication, writes only a
/// uniquely owned frame and gives consumers read-only access until their
/// command buffers finish.
final class MetalFrame: @unchecked Sendable {
    let texture: any MTLTexture
    fileprivate let buffer: (any MTLBuffer)?

    var pixels: UnsafeRawBufferPointer? {
        guard let buffer else { return nil }
        return UnsafeRawBufferPointer(start: buffer.contents(), count: buffer.length)
    }

    fileprivate init(texture: any MTLTexture, buffer: (any MTLBuffer)?) {
        self.texture = texture
        self.buffer = buffer
    }
}

/// Each pool belongs to one producer, either the locked frame store or
/// the main-actor renderer. Allocate on demand and reuse the same slots.
struct MetalFramePool: Sendable {
    private let device: any MTLDevice
    private let linear: Bool
    private let alignment: Int
    private let maximumDimension: Int
    private var width = 0
    private var height = 0
    private var unavailable = false
    private var frames: [MetalFrame] = []

    init(device: any MTLDevice, linear: Bool) {
        self.device = device
        self.linear = linear
        // The supported Macs and iOS devices allow 16K two-dimensional
        // textures. Apple GPU family 10 raises both dimensions to 32K.
        maximumDimension = device.supportsFamily(.apple10) ? 32_768 : 16_384
        alignment = linear ? device.minimumLinearTextureAlignment(for: .bgra8Unorm) : 1
    }

    mutating func write(width: Int, height: Int, _ fill: (UnsafeMutableRawBufferPointer) -> Void) -> MetalFrame? {
        guard let frame = writable(width: width, height: height), let buffer = frame.buffer else { return nil }
        fill(UnsafeMutableRawBufferPointer(start: buffer.contents(), count: buffer.length))
        return frame
    }

    func supports(width: Int, height: Int) -> Bool {
        width > 0 && height > 0 && width <= maximumDimension && height <= maximumDimension
    }

    mutating func writable(width: Int, height: Int) -> MetalFrame? {
        guard supports(width: width, height: height) else { return nil }
        if width != self.width || height != self.height {
            self.width = width
            self.height = height
            frames.removeAll(keepingCapacity: true)
            unavailable = alignment < 1 || (width * 4) % alignment != 0
        }
        guard !unavailable else { return nil }
        for index in frames.indices {
            if isKnownUniquelyReferenced(&frames[index]) { return frames[index] }
        }
        // Three GPU submissions, a pending refresh and a writer. A slow
        // consumer must never force a wait or an unbounded queue.
        guard frames.count < 5 else { return nil }
        let descriptor = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: .bgra8Unorm, width: width, height: height, mipmapped: false)
        descriptor.usage = .shaderRead
        descriptor.storageMode = .shared
        let buffer: (any MTLBuffer)?
        let texture: (any MTLTexture)?
        if linear {
            buffer = device.makeBuffer(length: width * height * 4, options: .storageModeShared)
            texture = buffer?.makeTexture(descriptor: descriptor, offset: 0, bytesPerRow: width * 4)
        } else {
            buffer = nil
            texture = device.makeTexture(descriptor: descriptor)
        }
        guard let texture else {
            unavailable = linear && frames.isEmpty
            return nil
        }
        let frame = MetalFrame(texture: texture, buffer: buffer)
        frames.append(frame)
        return frame
    }
}
