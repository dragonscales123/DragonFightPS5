#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 wPos;
layout(location = 1) in vec3 wNrm;
layout(push_constant) uniform PC { mat4 model; vec4 color; vec4 params; } pc;
layout(location = 0) out vec4 outColor;
void main()
{
	vec3 n = normalize(wNrm);
	vec3 c;
	if (pc.params.x == 2.0) {          // emissive
		c = pc.color.rgb * pc.params.z;
	} else if (pc.params.x == 1.0 && pc.params.w > 0.5) {   // the sea, matched to the painted backdrop
		vec3 V = normalize(sc.camPos.xyz - wPos);
		vec3 L = normalize(sc.lightDir.xyz);
		float fr = pow(1.0 - max(dot(n, V), 0.0), 4.0);
		float diff = max(dot(n, L), 0.0);
		float spec = pow(max(dot(n, normalize(L + V)), 0.0), 90.0);
		vec3 far = pow(vec3(0.471, 0.655, 0.718), vec3(2.2));   // the painting's far sea (#78a7b7)
		c = pc.color.rgb * (0.78 + 0.3 * diff) + sc.sunCol.rgb * spec * 0.7;
		c = mix(c, far * 1.15, fr * 0.5);
		float d = length(sc.camPos.xyz - wPos);
		c = mix(c, far, smoothstep(28.0, 62.0, d) * 0.85);      // runs into the painted sea
		vec3 h = sc.skyBot.rgb / max(max(sc.skyBot.r, sc.skyBot.g), max(sc.skyBot.b, 1e-3));
		c *= mix(vec3(1.0), h, 0.35) * 1.05;                    // same time-of-day tint as the painting
		outColor = finish(c, pc.color.a);
		return;
	} else if (pc.params.x == 1.0) {   // the sea
		vec3 V = normalize(sc.camPos.xyz - wPos);
		float fr = pow(1.0 - max(dot(n, V), 0.0), 4.0);
		c = shade(pc.color.rgb, n, wPos, 0.85);
		c = mix(c, sc.skyBot.rgb, fr * 0.6);
	} else {
		c = shade(pc.color.rgb, n, wPos, pc.params.y);
	}
	outColor = finish(fogged(c, wPos), pc.color.a);
}
