#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
// The painted panorama: one quad, its corners made here; placement in pc.model
layout(push_constant) uniform PC { mat4 model; vec4 color; vec4 params; } pc;
layout(location = 0) out vec3 wPos;
layout(location = 1) out vec2 uv;
void main()
{
	const vec2 c[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(0, 1));
	vec2 k = c[gl_VertexIndex];
	vec4 wp = pc.model * vec4(k.x - 0.5, k.y - 0.5, 0.0, 1.0);
	wPos = wp.xyz;
	uv = vec2(k.x, 1.0 - k.y);
	gl_Position = sc.proj * sc.view * wp;
}
