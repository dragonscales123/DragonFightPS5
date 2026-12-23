#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
// Static scenery (towers, islands, the castle): same inputs as skin.vert, no skinning
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inJoint;
layout(location = 4) in vec4 inWeight;
layout(set = 1, binding = 0) uniform Inst { mat4 model; mat4 joints[24]; vec4 tint; } ins;
layout(location = 0) out vec3 wPos;
layout(location = 1) out vec3 wNrm;
layout(location = 2) out vec2 uv;
void main()
{
	vec3 p = inPos, n = inNormal;
	if (ins.tint.x > 4.5) {
		// the shark: tint.y = how far the mouth is open, tint.w = swim phase
		float shut = (1.0 - ins.tint.y) * mix(0.35, 1.0, smoothstep(-0.25, 0.15, p.z));
		float m = clamp((p.y - 0.29) / 0.34, 0.0, 1.0);                // the gap between the lips
		p.y -= shut * 0.21 * m * m * (3.0 - 2.0 * m);
		float w = clamp((0.05 - p.y) / 0.95, 0.0, 1.0);                // the body sways, the tail most
		float a = sin(ins.tint.w - w * 1.6) * 0.42 * w * w;
		p.x += a;
		n.y += n.x * cos(ins.tint.w - w * 1.6) * 0.3 * w;
	}
	vec4 wp = ins.model * vec4(p, 1.0);
	wPos = wp.xyz;
	wNrm = normalize(transpose(inverse(mat3(ins.model))) * n);   // models are stretched to fit
	uv = inUV;
	gl_Position = sc.proj * sc.view * wp;
}
