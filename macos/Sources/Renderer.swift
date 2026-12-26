import Metal
import AppKit
import simd

final class FluidRenderer {
    static let headerFloats = 80
    static let maxTrailNodes = 128
    static let maxParticles = 48
    static let trailBase = headerFloats
    static let particleBase = headerFloats + maxTrailNodes * 4
    static let uniformFloats = headerFloats + maxTrailNodes * 4 + 1 + maxParticles * 4

    let device: MTLDevice
    let queue: MTLCommandQueue
    let pipeline: MTLRenderPipelineState
    private let dummySkinTexture: MTLTexture
    private var cachedSkinPath: String = ""
    private var cachedSkinTexture: MTLTexture?
    private var cachedSkinAspect: Float = 1.0
    private var cachedSkinHotNorm: SIMD2<Float> = SIMD2<Float>(0, 0)
    private(set) var compileError: String?

    static func diagnose() -> String {
        guard let dev = MTLCreateSystemDefaultDevice() else { return "MTLCreateSystemDefaultDevice -> nil" }
        do {
            let lib = try dev.makeLibrary(source: kShaderSource, options: MTLCompileOptions())
            return "device ok; functions=\(lib.functionNames.joined(separator: ","))"
        } catch {
            return "compile error: \(error)"
        }
    }

    init?() {
        guard let dev = MTLCreateSystemDefaultDevice() else {
            compileError = "MTLCreateSystemDefaultDevice failed"
            return nil
        }
        guard let q = dev.makeCommandQueue() else {
            compileError = "makeCommandQueue failed"
            return nil
        }
        device = dev
        queue = q

        let dummyDesc = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm, width: 1, height: 1, mipmapped: false)
        dummyDesc.usage = [.shaderRead]
        guard let dummy = dev.makeTexture(descriptor: dummyDesc) else {
            compileError = "dummy texture failed"
            return nil
        }
        var zeroPx: [UInt8] = [0, 0, 0, 0]
        dummy.replace(region: MTLRegionMake2D(0, 0, 1, 1), mipmapLevel: 0, withBytes: &zeroPx, bytesPerRow: 4)
        dummySkinTexture = dummy

        let opts = MTLCompileOptions()
        do {
            let lib = try dev.makeLibrary(source: kShaderSource, options: opts)
            guard let vfn = lib.makeFunction(name: "vs_main"),
                  let ffn = lib.makeFunction(name: "fs_main") else {
                compileError = "shader functions missing"
                return nil
            }
            let desc = MTLRenderPipelineDescriptor()
            desc.vertexFunction = vfn
            desc.fragmentFunction = ffn
            desc.colorAttachments[0].pixelFormat = .bgra8Unorm
            desc.colorAttachments[0].isBlendingEnabled = true
            desc.colorAttachments[0].rgbBlendOperation = .add
            desc.colorAttachments[0].alphaBlendOperation = .add
            desc.colorAttachments[0].sourceRGBBlendFactor = .one
            desc.colorAttachments[0].destinationRGBBlendFactor = .oneMinusSourceAlpha
            desc.colorAttachments[0].sourceAlphaBlendFactor = .one
            desc.colorAttachments[0].destinationAlphaBlendFactor = .oneMinusSourceAlpha
            pipeline = try dev.makeRenderPipelineState(descriptor: desc)
        } catch {
            compileError = String(describing: error)
            return nil
        }
    }

    private func ensureCustomSkinLoaded(path: String) -> Bool {
        let trimmed = path.trimmingCharacters(in: .whitespacesAndNewlines)
        if trimmed.isEmpty {
            cachedSkinPath = ""
            cachedSkinTexture = nil
            return false
        }
        if trimmed == cachedSkinPath {
            return cachedSkinTexture != nil
        }
        cachedSkinPath = trimmed
        cachedSkinTexture = nil

        var resolvedURL = URL(fileURLWithPath: trimmed)
        if !FileManager.default.fileExists(atPath: resolvedURL.path) {
            let alt = ConfigStore.supportDir.appendingPathComponent(trimmed)
            if FileManager.default.fileExists(atPath: alt.path) {
                resolvedURL = alt
            } else {
                return false
            }
        }
        guard let img = NSImage(contentsOf: resolvedURL),
              let cg = img.cgImage(forProposedRect: nil, context: nil, hints: nil) else {
            return false
        }
        let w = Swift.min(Swift.max(cg.width, 1), 512)
        let h = Swift.min(Swift.max(cg.height, 1), 512)
        var bytes = [UInt8](repeating: 0, count: w * h * 4)
        let cs = CGColorSpaceCreateDeviceRGB()
        let info = CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue)
        guard let ctx = CGContext(data: &bytes, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: cs, bitmapInfo: info.rawValue) else {
            return false
        }
        ctx.draw(cg, in: CGRect(x: 0, y: 0, width: w, height: h))

        // Auto-detect tip hotspot: top-most opaque pixel (ties broken left-most)
        var hotX = 0
        var hotY = 0
        outer: for y in 0..<h {
            for x in 0..<w {
                if bytes[(y * w + x) * 4 + 3] >= 128 {
                    hotX = x
                    hotY = y
                    break outer
                }
            }
        }

        let desc = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm, width: w, height: h, mipmapped: false)
        desc.usage = [.shaderRead]
        guard let tex = device.makeTexture(descriptor: desc) else { return false }
        tex.replace(region: MTLRegionMake2D(0, 0, w, h), mipmapLevel: 0, withBytes: bytes, bytesPerRow: w * 4)
        cachedSkinTexture = tex
        cachedSkinAspect = Float(w) / Float(Swift.max(h, 1))
        cachedSkinHotNorm = SIMD2<Float>(Float(hotX) / Float(w), Float(hotY) / Float(h))
        return true
    }

    func uniforms(snapshot: MotionSnapshot,
                  config: AppConfig,
                  theme: ThemeColors,
                  originGlobal: CGPoint,
                  drawableSize: CGSize,
                  scale: CGFloat,
                  showArrow: Bool) -> [Float] {
        var u = [Float](repeating: 0, count: FluidRenderer.uniformFloats)
        u[0] = Float(originGlobal.x)
        u[1] = Float(originGlobal.y)
        u[2] = Float(drawableSize.width)
        u[3] = Float(drawableSize.height)
        u[4] = snapshot.headX
        u[5] = snapshot.headY
        u[6] = snapshot.morph
        u[7] = snapshot.arrowAngle
        u[8] = config.arrowSize
        u[9] = config.trailWidth * 0.5 * theme.trailWidthScale
        u[10] = Float(scale)
        u[11] = (showArrow && config.cursorStyle != .native) ? 1 : 0
        u[12] = snapshot.clickScale
        u[13] = config.trailOpacity * theme.trailAlphaScale
        u[14] = theme.glowBoost
        let count = Swift.min(snapshot.trail.count, FluidRenderer.maxTrailNodes)
        u[15] = Float(count)

        func put(_ base: Int, _ c: SIMD4<Float>) {
            u[base] = c.x
            u[base + 1] = c.y
            u[base + 2] = c.z
            u[base + 3] = c.w
        }
        put(16, theme.arrowFill)
        put(20, theme.arrowRim)
        put(24, theme.arrowShadow)
        put(28, theme.trailCore)
        put(32, theme.trailEdge)
        put(36, theme.trailCoreEnd)
        put(40, theme.trailEdgeEnd)
        u[44] = theme.glowMode
        u[45] = config.edgeSharpness
        u[46] = clampf(snapshot.speed / Swift.max(config.morphFullSpeed * 1.6, 1.0), 0.0, 1.5)
        u[47] = config.effectiveSpeedTint
        put(48, theme.trailHot)
        let s0 = config.morphFullSpeed * 1.05
        let s1 = config.morphFullSpeed * 2.2
        u[52] = clampf((snapshot.speed - s0) / Swift.max(s1 - s0, 1.0), 0.0, 1.0) * config.effectiveSlashAmount
        u[53] = snapshot.flash

        // Extended parity parameters (54..79)
        u[54] = Float(config.cursorStyle.shaderIndex)
        u[55] = Float(config.trailStyle.shaderIndex)
        u[56] = Float(config.morphAnimation.shaderIndex)
        u[57] = snapshot.timeSec
        u[58] = Float(snapshot.prevShape)
        u[59] = Float(snapshot.currShape)
        u[60] = snapshot.shapeBlend
        u[61] = snapshot.curveSpin
        u[62] = snapshot.masterOpacity
        u[63] = snapshot.breathWave
        u[64] = config.glowWidth
        u[65] = snapshot.clickPulse
        u[66] = snapshot.clickX
        u[67] = snapshot.clickY
        put(68, theme.glowColor2)
        u[72] = config.customSkinOffsetX
        u[73] = config.customSkinOffsetY
        let useSkin = (config.cursorStyle == .customskin) && ensureCustomSkinLoaded(path: config.customSkinPath)
        u[74] = useSkin ? 1.0 : 0.0
        u[75] = cachedSkinAspect
        u[76] = cachedSkinHotNorm.x
        u[77] = cachedSkinHotNorm.y
        u[78] = config.realInvertCursor ? 1.0 : 0.0
        u[79] = 0.0

        for i in 0..<count {
            let n = snapshot.trail[i]
            let b = FluidRenderer.trailBase + i * 4
            u[b] = n.x
            u[b + 1] = n.y
            u[b + 2] = n.radius * theme.trailWidthScale
            u[b + 3] = n.alpha
        }

        let pb = FluidRenderer.particleBase
        let pcount = Swift.min(snapshot.particles.count, FluidRenderer.maxParticles)
        u[pb] = Float(pcount)
        for i in 0..<pcount {
            let p = snapshot.particles[i]
            let b = pb + 1 + i * 4
            u[b] = p.x
            u[b + 1] = p.y
            u[b + 2] = p.radius
            u[b + 3] = p.alpha
        }
        return u
    }

    @discardableResult
    func draw(into pass: MTLRenderPassDescriptor,
              drawable: MTLDrawable?,
              uniforms u: [Float]) -> MTLCommandBuffer? {
        guard let cmd = queue.makeCommandBuffer(),
              let enc = cmd.makeRenderCommandEncoder(descriptor: pass) else { return nil }
        enc.setRenderPipelineState(pipeline)
        u.withUnsafeBytes { raw in
            if let base = raw.baseAddress {
                enc.setFragmentBytes(base, length: u.count * MemoryLayout<Float>.size, index: 0)
            }
        }
        enc.setFragmentTexture(cachedSkinTexture ?? dummySkinTexture, index: 0)
        enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
        enc.endEncoding()
        if let d = drawable {
            cmd.present(d)
        }
        cmd.commit()
        return cmd
    }
}
