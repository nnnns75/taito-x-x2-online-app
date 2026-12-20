import sys,shutil
p=sys.argv[1]; s=open(p).read()
shutil.copy(p,p+'.avant-video')
def rep(a,b):
    global s
    assert s.count(a)==1,(p,a[:60],s.count(a)); s=s.replace(a,b)
rep('float2 texel; float2 pad; };\\n"','float2 texel; float2 pad; float4 v0; float4 v1; };\\n"')
rep('''    "  float3 c = t0.Sample(s0, i.uv).rgb;\\n"''','''    "  float2 uv = i.uv; float edge = 1; float2 cc0 = i.uv * 2 - 1;\\n"
    "  if (v0.x > 0) { float2 d = cc0 * (1 + v0.x * 0.45 * cc0.yx * cc0.yx); float2 e = abs(d); edge = 1 - smoothstep(0.988, 1.0, max(e.x, e.y)); uv = d * 0.5 + 0.5; if (edge <= 0) return float4(0, 0, 0, 1); }\\n"
    "  float3 c = t0.Sample(s0, uv).rgb;\\n"''')
rep('acc += t0.Sample(s1, i.uv + float2(x, y) * texel * 2.5).rgb;','acc += t0.Sample(s1, uv + float2(x, y) * texel * 2.5).rgb;')
rep('''    "  if (scan > 0) { float k = abs(sin(i.uv.y * lines * 3.14159265)); c *= lerp(1.0, 0.72 + 0.36 * k, scan); }\\n"''','''    "  if (v1.x > 0) { float3 gl = (t0.Sample(s1, uv + float2(texel.x * 3, 0)).rgb + t0.Sample(s1, uv - float2(texel.x * 3, 0)).rgb + t0.Sample(s1, uv + float2(0, texel.y * 3)).rgb + t0.Sample(s1, uv - float2(0, texel.y * 3)).rgb) * 0.25; c += v1.x * max(gl - 0.35, 0) * 1.2; }\\n"
    "  if (scan > 0) { float k = abs(sin(uv.y * lines * 3.14159265)); if (v1.z > 0) c *= 1.0 - scan * 0.8 * (1.0 - k); else c *= lerp(1.0, 0.72 + 0.36 * k, scan); }\\n"
    "  if (v0.y > 0) { float ph = fmod(floor(i.pos.x), 3.0); float3 m = float3(ph < 0.5 ? 1 : 0, abs(ph - 1.0) < 0.5 ? 1 : 0, ph > 1.5 ? 1 : 0); c *= lerp(float3(1, 1, 1), m * 2.0 + 0.4, v0.y); }\\n"
    "  if (v1.y != 0.5) { float l = dot(c, float3(0.299, 0.587, 0.114)); c = lerp(l.xxx, c, v1.y * 2.0); }\\n"
    "  c *= v0.w * 2.0; c *= 1.0 - v0.z * 0.6 * dot(cc0, cc0) * 0.5;\\n"''')
rep('"  return float4(c, 1); }\\n";','"  c *= edge; return float4(c, 1); }\\n";')
# env parameters
rep('static void release_views() {','''// Effets vidéo du launcher (X2VID_*, 0-100) : CURVE écran bombé, SCAN scanlines, MASK masque de phosphore, VIGN vignette,
// BRIGHT luminosité (50 neutre), BLOOM halo, SAT saturation (50 neutre). Rien de réglé : image inchangée.
static float vid_v[8]; static bool vid_on, vid_scan_set;
static void vid_init() {
    static bool done; if (done) return; done = true;
    static const char* n[] = {"X2VID_CURVE", "X2VID_MASK", "X2VID_VIGN", "X2VID_BRIGHT", "X2VID_BLOOM", "X2VID_SAT", "X2VID_SCAN"};
    static const int neutral[] = {0, 0, 0, 50, 0, 50, 0};
    for (int i = 0; i < 7; i++) {
        const char* v = getenv(n[i]); int x = v && *v ? atoi(v) : neutral[i];
        if (x < 0) x = 0; if (x > 100) x = 100;
        vid_v[i] = x / 100.0f; if (x != neutral[i]) vid_on = true;
    }
    vid_scan_set = getenv("X2VID_SCAN") && *getenv("X2VID_SCAN") && atoi(getenv("X2VID_SCAN")) > 0;
}

static void release_views() {''')
rep('bd.ByteWidth = 32;','bd.ByteWidth = 64;')
rep('''        f[6] = f[7] = 0;''','''        f[6] = f[7] = 0;
        vid_init();
        if (vid_scan_set) f[2] = vid_v[6];
        f[8] = vid_v[0]; f[9] = vid_v[1]; f[10] = vid_v[2]; f[11] = vid_v[3];
        f[12] = vid_v[4]; f[13] = vid_v[5]; f[14] = vid_scan_set ? 1.0f : 0.0f; f[15] = 0;''')
rep('} else if (g_blit_dim > 0 || g_blit_blur > 0 || g_blit_scan > 0) {','} else if (g_blit_dim > 0 || g_blit_blur > 0 || g_blit_scan > 0 || (vid_init(), vid_on)) {')
open(p,'w').write(s); print("ok",p)
