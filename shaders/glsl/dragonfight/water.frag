#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_nonuniform_qualifier : require
#include "common.glsl"
// The sea: Gerstner swell from prim.vert, fine ripples here, Fresnel, deep and
// shallow colour, sun glints, foam, and reflections traced with ray queries
// against the dragons, balloons and scenery. Rays that miss everything carry on
// to the painted backdrop, so the painting reflects too.
layout(location = 0) in vec3 wPos;
layout(location = 1) in vec3 wNrm;
layout(push_constant) uniform PC { mat4 model; vec4 color; vec4 params; } pc;  // params: x 1, y rays on, z waterline y, w 1
layout(set = 1, binding = 0) uniform accelerationStructureEXT tlas;
struct RtInst { uvec2 idx; uvec2 pn; uvec2 uv; uint pnStride; uint nrmOff; uint uvStride; int tex; int tier; uint pad; vec4 color; };
layout(std430, set = 1, binding = 1) readonly buffer Insts { RtInst inst[]; };
layout(set = 1, binding = 2) uniform sampler2D tex[13];  // pip, thornback, tower, first island, castle, backdrop, islands 1-7
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer Fl { float f[]; };
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer Ui { uint u[]; };
layout(location = 0) out vec4 outColor;

// the painted backdrop (drawBackdrop in dragonfight.cpp): z -40, 72 wide, its shoreline row .72 on the waterline
const float BACK_Z = -40.0, BACK_W = 72.0, BACK_H = 72.0 * 768.0 / 1344.0, BACK_SHORE = 0.72;
// towers (drawScenery): 6 wide, inner wall 0.1 past the ledge edge at x = +-7.5, 4.2 deep; castle island
const vec2 TOWER_C = vec2(10.4, 0.0), TOWER_H = vec2(3.0, 2.1);
const vec2 CASTLE_C = vec2(-11.5, -27.0);
const float CASTLE_R = 3.4;

float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p)
{
	vec2 i = floor(p), f = fract(p);
	vec2 u = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1, 0)), u.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), u.x), u.y);
}
float fbm(vec2 p) { return vnoise(p) * 0.55 + vnoise(p * 2.13 + 7.1) * 0.3 + vnoise(p * 4.7 + 3.3) * 0.15; }

vec3 todTint(vec3 c)
{
	vec3 h = sc.skyBot.rgb / max(max(sc.skyBot.r, sc.skyBot.g), max(sc.skyBot.b, 1e-3));
	return c * mix(vec3(1.0), h, 0.35) * 1.05;
}

// fine ripples: slope of six short waves (analytic), faded with distance
vec2 ripples(vec2 p, float t)
{
	const vec4 R[6] = vec4[](vec4(0.83, 0.55, 1.7, 0.026), vec4(-0.45, 0.89, 1.15, 0.018), vec4(0.98, -0.2, 0.82, 0.012),
	                         vec4(-0.7, -0.71, 0.57, 0.008), vec4(0.2, 0.98, 0.41, 0.006), vec4(0.6, -0.8, 0.31, 0.004));
	vec2 g = vec2(0.0);
	for (int i = 0; i < 6; i++) {
		vec2 d = R[i].xy;
		float k = 6.2831853 / R[i].z;
		float ph = dot(d, p) * k + t * sqrt(9.8 * k) * 0.55;
		g += d * k * R[i].w * cos(ph);
	}
	return g;
}

vec3 rgb2hsv(vec3 c) {
	vec4 K = vec4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
	vec4 p = mix(vec4(c.bg, K.wz), vec4(c.gb, K.xy), step(c.b, c.g));
	vec4 q = mix(vec4(p.xyw, c.r), vec4(c.r, p.yzx), step(p.x, c.r));
	float d = q.x - min(q.w, q.y);
	return vec3(abs(q.z + (q.w - q.y) / (6.0 * d + 1e-10)), d / (q.x + 1e-10), q.x);
}
vec3 hsv2rgb(vec3 c) {
	vec3 p = abs(fract(c.xxx + vec3(1.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);
	return c.z * mix(vec3(1.0), clamp(p - 1.0, 0.0, 1.0), c.y);
}
vec3 tierColour(vec3 s, int tier)   // the rivals' toughness colours, as skin.frag
{
	if (tier <= 0) return s;
	vec3 h = rgb2hsv(s);
	if (tier == 3) { if (h.y > 0.18) { h.x = fract(h.x + 0.52); s = hsv2rgb(h); } return s; }   // player 2
	float hue = h.x * 360.0;
	if ((hue > 295.0 || hue < 14.0) && h.y > 0.1) {
		h.x = (tier == 1 ? 172.0 : 44.0) / 360.0;
		h.z *= tier == 1 ? 0.92 : 1.0;
		s = hsv2rgb(h);
	}
	return s;
}

// what a reflection ray sees when it misses everything: the painting, else sky
vec3 environment(vec3 ro, vec3 rd)
{
	vec3 sky = mix(sc.skyBot.rgb, sc.skyTop.rgb, clamp(rd.y * 1.6, 0.0, 1.0));
	if (rd.z < -1e-3) {
		float t = (BACK_Z - ro.z) / rd.z;
		vec3 q = ro + rd * t;
		float cy = pc.params.z + (BACK_SHORE - 0.5) * BACK_H;
		vec2 uv = vec2(q.x / BACK_W + 0.5, 0.5 - (q.y - cy) / BACK_H);
		if (uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0) {
			vec3 c = pow(textureLod(tex[5], uv, 0.5).rgb, vec3(2.2));
			return fogged(c, q);   // main() tints everything once
		}
	}
	return sky;
}

vec3 shadeHit(rayQueryEXT rq, vec3 ro, vec3 rd)
{
	int id = rayQueryGetIntersectionInstanceIdEXT(rq, true);
	int prim = rayQueryGetIntersectionPrimitiveIndexEXT(rq, true);
	vec2 bc = rayQueryGetIntersectionBarycentricsEXT(rq, true);
	vec3 b = vec3(1.0 - bc.x - bc.y, bc.x, bc.y);
	RtInst I = inst[id];
	Ui ix = Ui(I.idx);
	uint i0 = ix.u[prim * 3], i1 = ix.u[prim * 3 + 1], i2 = ix.u[prim * 3 + 2];
	Fl pn = Fl(I.pn);
	uint o0 = i0 * I.pnStride + I.nrmOff, o1 = i1 * I.pnStride + I.nrmOff, o2 = i2 * I.pnStride + I.nrmOff;
	vec3 n = vec3(pn.f[o0], pn.f[o0 + 1], pn.f[o0 + 2]) * b.x + vec3(pn.f[o1], pn.f[o1 + 1], pn.f[o1 + 2]) * b.y
	       + vec3(pn.f[o2], pn.f[o2 + 1], pn.f[o2 + 2]) * b.z;
	mat4x3 o2w = rayQueryGetIntersectionObjectToWorldEXT(rq, true);
	n = normalize(transpose(inverse(mat3(o2w))) * n);
	if (dot(n, rd) > 0.0) n = -n;
	vec3 albedo = I.color.rgb;
	if (I.tex >= 0) {
		Fl uvb = Fl(I.uv);
		vec2 uv = vec2(uvb.f[i0 * I.uvStride], uvb.f[i0 * I.uvStride + 1]) * b.x + vec2(uvb.f[i1 * I.uvStride], uvb.f[i1 * I.uvStride + 1]) * b.y
		        + vec2(uvb.f[i2 * I.uvStride], uvb.f[i2 * I.uvStride + 1]) * b.z;
		vec3 s = textureLod(tex[nonuniformEXT(I.tex)], uv, 1.0).rgb;
		albedo *= pow(tierColour(s, I.tier), vec3(2.2));
	}
	vec3 p = ro + rd * rayQueryGetIntersectionTEXT(rq, true);
	vec3 L = normalize(sc.lightDir.xyz);
	vec3 hemi = mix(sc.ground.rgb, sc.skyTop.rgb, n.y * 0.5 + 0.5) * sc.sunCol.w;
	vec3 c = albedo * (hemi + sc.sunCol.rgb * max(dot(n, L), 0.0));
	return fogged(c, p);
}

float sdBox(vec2 p, vec2 h) { vec2 d = abs(p) - h; return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0); }

void main()
{
	const float t = sc.misc.x;
	vec3 V = normalize(sc.camPos.xyz - wPos);
	vec3 L = normalize(sc.lightDir.xyz);
	float dist = length(sc.camPos.xyz - wPos);
	float near = 1.0 - smoothstep(12.0, 58.0, dist) * 0.75;

	// swell normal from the vertex shader plus fine ripples
	vec2 g = ripples(wPos.xz, t) * near;
	vec3 N = normalize(vec3(wNrm.x - g.x, wNrm.y, wNrm.z - g.y));
	// reflections: the camera looks across the sea at a low angle, so full-strength wave
	// slopes scatter reflection rays and smear the image; real water mirrors through its swell
	vec3 Nr = normalize(vec3((wNrm.x - g.x * 0.25) * 0.3, 1.0, (wNrm.z - g.y * 0.25) * 0.3));

	float cosV = max(dot(N, V), 0.0);
	float F = 0.02 + 0.98 * pow(1.0 - cosV, 5.0);

	// water body: deeper blue looking down into it, lighter teal at grazing angles, light through crests
	vec3 deep = pow(vec3(0.06, 0.29, 0.40), vec3(2.2));
	vec3 shallow = pow(vec3(0.24, 0.60, 0.68), vec3(2.2));
	vec3 body = mix(shallow, deep, smoothstep(0.05, 0.6, cosV));
	float crest = clamp((wPos.y - pc.params.z) / 0.28, 0.0, 1.0);
	body += shallow * sc.sunCol.rgb * crest * crest * 0.45 * (0.4 + 0.6 * max(dot(-V, L) * 0.5 + 0.5, 0.0));
	body *= sc.sunCol.w * 0.5 + 0.5 * max(L.y, 0.2);

	// reflection
	vec3 R = reflect(-V, Nr);
	R.y = max(R.y, 0.015);
	R = normalize(R);
	vec3 ro = wPos + vec3(0.0, 0.03, 0.0);
	vec3 refl;
	bool hit = false;
	if (pc.params.y > 0.5) {
		rayQueryEXT rq;
		rayQueryInitializeEXT(rq, tlas, gl_RayFlagsOpaqueEXT, 0xFF, ro, 0.02, R, 160.0);
		while (rayQueryProceedEXT(rq)) {}
		if (rayQueryGetIntersectionTypeEXT(rq, true) == gl_RayQueryCommittedIntersectionTriangleEXT) {
			refl = shadeHit(rq, ro, R);
			hit = true;
		} else {
			refl = environment(ro, R);
		}
	} else {
		refl = environment(ro, R);
	}

	float Fr = 0.02 + 0.98 * pow(1.0 - max(dot(Nr, V), 0.0), 5.0);
	vec3 c = mix(body, refl, clamp(Fr * 1.35 + 0.06, 0.0, 1.0));

	// sun glints on the ripples (not where something blocks the sun's reflection)
	if (!hit) {
		vec3 Rs = reflect(-V, N);
		float s = max(dot(Rs, L), 0.0);
		c += sc.sunCol.rgb * (pow(s, 700.0) * 9.0 + pow(s, 90.0) * 0.35) * near;
	}

	// foam: on the steepest crests, and around the towers and the castle island
	vec2 fp = wPos.xz * vec2(1.6, 2.2);
	float n1 = fbm(fp + vec2(t * 0.35, -t * 0.2)), n2 = fbm(fp * 2.1 - vec2(t * 0.5, t * 0.3));
	float foam = smoothstep(0.82, 1.05, crest + n1 * 0.3) * 0.6;
	float dTower = sdBox(vec2(abs(wPos.x), wPos.z) - TOWER_C, TOWER_H);
	float dCastle = length((wPos.xz - CASTLE_C) * vec2(1.0, 1.1)) - CASTLE_R;
	float edge = min(dTower, dCastle);
	float ring = (1.0 - smoothstep(0.0, 0.55 + 0.35 * n1, edge)) * step(-0.2, edge);
	ring += (1.0 - smoothstep(0.55, 1.4, edge)) * smoothstep(0.55, 0.75, n2) * 0.6;
	foam = clamp(max(foam, ring * (0.55 + 0.45 * n2)), 0.0, 1.0);

	// far off, run into the painted sea
	vec3 far = pow(vec3(0.471, 0.655, 0.718), vec3(2.2));
	c = mix(c, far * mix(vec3(1.0), refl, 0.25), smoothstep(34.0, 64.0, dist) * 0.6);
	c = todTint(c);
	// foam last and nearly white (only a hint of the light's colour), so it never reads as sand
	float sunLum = dot(sc.sunCol.rgb, vec3(0.3, 0.55, 0.15));
	vec3 foamCol = vec3(0.86, 0.92, 0.95) * mix(vec3(1.0), sc.sunCol.rgb / max(sunLum, 1e-3), 0.12) * clamp(0.45 + 0.4 * sunLum, 0.4, 1.1);
	c = mix(c, foamCol, foam * 0.8 * (1.0 - smoothstep(34.0, 64.0, dist) * 0.6));
	outColor = finish(c, pc.color.a);
}
