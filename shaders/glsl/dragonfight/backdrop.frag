#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(push_constant) uniform PC { mat4 model; vec4 color; vec4 params; } pc;
layout(location = 0) in vec3 wPos;
layout(location = 1) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D paint;
layout(location = 0) out vec4 outColor;
void main()
{
	vec3 s = texture(paint, clamp(uv, vec2(0.001), vec2(0.999))).rgb;  // sRGB-encoded painting
	vec3 c = pow(s, vec3(2.2));
	// take on the time of day: lean toward the horizon colour, a little
	vec3 h = sc.skyBot.rgb / max(max(sc.skyBot.r, sc.skyBot.g), max(sc.skyBot.b, 1e-3));
	c *= mix(vec3(1.0), h, pc.params.y);
	c *= pc.params.z;                                           // brightness
	outColor = finish(fogged(c, wPos), 1.0);
}
