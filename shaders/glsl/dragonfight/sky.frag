#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;
void main()
{
	vec3 c = mix(sc.skyTop.rgb, sc.skyBot.rgb, smoothstep(0.0, 0.85, uv.y));
	vec2 d = (uv * 2.0 - 1.0) - sc.sunScreen.xy;
	d.x *= 16.0 / 9.0;
	float r = length(d);
	c += sc.sunCol.rgb * (exp(-r * r / (sc.sunScreen.z * sc.sunScreen.z)) * 0.55 + smoothstep(sc.sunScreen.z * 0.32, sc.sunScreen.z * 0.28, r) * 0.9);
	outColor = finish(c, 1.0);
}
