#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 wPos;
layout(location = 1) in vec3 wNrm;
layout(location = 2) in vec2 uv;
layout(set = 1, binding = 0) uniform Inst { mat4 model; mat4 joints[24]; vec4 tint; } ins;
layout(set = 2, binding = 0) uniform sampler2D baseColor;
layout(location = 0) out vec4 outColor;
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
vec3 recolour(vec3 s, float tier)
{
	if (tier < 0.5) return s;
	vec3 h = rgb2hsv(s);
	if (tier > 2.5) {                                  // player 2: orange to blue, purple to green
		if (h.y > 0.18) { h.x = fract(h.x + 0.52); s = hsv2rgb(h); }
		return s;
	}
	float hue = h.x * 360.0;
	if ((hue > 295.0 || hue < 14.0) && h.y > 0.1) {    // the rivals' pink: teal or gold
		h.x = (tier < 1.5 ? 172.0 : 44.0) / 360.0;
		h.z *= tier < 1.5 ? 0.92 : 1.0;
		s = hsv2rgb(h);
	}
	return s;
}
void main()
{
	vec3 s = texture(baseColor, uv).rgb;               // sRGB-encoded texels
	// tint.x: 0 as painted, 1 teal rival, 2 gold rival, 3 player 2 (blue Pip);
	// tint.z/w: a rival's colour before it powered up, and how far it has blended to tint.x
	if (ins.tint.x < 3.5 && (ins.tint.x > 0.5 || ins.tint.z > 0.5)) s = mix(recolour(s, ins.tint.z), recolour(s, ins.tint.x), ins.tint.w);
	vec3 base = pow(s, vec3(2.2));
	vec3 n = normalize(wNrm);
	// tint.z < 0: a mirrored model, whose front faces show as back faces
	if (gl_FrontFacing == (ins.tint.z < 0.0)) n = -n;
	if (ins.tint.x > 3.5 && ins.tint.x < 4.5) {
		// a storm cloud: matte, soft light that wraps round it, stormy underneath; tint.y lights it from inside
		vec3 V = normalize(sc.camPos.xyz - wPos);
		float facing = max(dot(n, V), 0.0);
		float h = clamp((wPos.y - ins.tint.w + 0.9) / 2.0, 0.0, 1.0);
		vec3 dark = mix(vec3(0.20, 0.22, 0.42), vec3(1.0), smoothstep(0.05, 0.85, h * 0.75 + (n.y * 0.5 + 0.5) * 0.25));
		float wrap = max((dot(n, normalize(sc.lightDir.xyz)) + 0.45) / 1.45, 0.0);
		vec3 hemi = mix(sc.ground.rgb, sc.skyTop.rgb, n.y * 0.5 + 0.5) * sc.sunCol.w;
		vec3 col = base * dark * (hemi + sc.sunCol.rgb * wrap * wrap) + sc.skyBot.rgb * pow(1.0 - facing, 3.0) * 0.18 * h;
		float lit = ins.tint.y * (0.12 + 2.4 * facing * facing * facing * (1.0 - 0.7 * h));
		col = mix(col, col * vec3(1.15, 0.95, 0.75), ins.tint.y) + (0.25 + base) * vec3(1.35, 0.95, 0.38) * lit;
		outColor = finish(fogged(col, wPos), 1.0);
		return;
	}
	vec3 c = shade(base, n, wPos, 0.45) + vec3(ins.tint.x > 4.5 ? 0.0 : ins.tint.y);
	outColor = finish(fogged(c, wPos), 1.0);
}
