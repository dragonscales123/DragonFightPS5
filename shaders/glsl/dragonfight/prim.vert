#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(push_constant) uniform PC { mat4 model; vec4 color; vec4 params; } pc;
layout(location = 0) out vec3 wPos;
layout(location = 1) out vec3 wNrm;
void main()
{
	vec4 wp = pc.model * vec4(inPos, 1.0);
	vec3 n = normalize(transpose(inverse(mat3(pc.model))) * inNormal);
	if (pc.params.x == 1.0) {          // the sea: four Gerstner waves (sharp crests, round troughs)
		const vec4 G[4] = vec4[](vec4(0.97, 0.24, 9.0, 0.13), vec4(0.78, -0.62, 6.2, 0.09),
		                         vec4(-0.32, 0.95, 4.4, 0.06), vec4(0.92, 0.39, 3.1, 0.04)); // dir xz, wavelength, amplitude
		float t = sc.misc.x;
		vec2 p = wp.xz;
		vec3 disp = vec3(0.0), nn = vec3(0.0, 1.0, 0.0);
		for (int i = 0; i < 4; i++) {
			vec2 d = normalize(G[i].xy);
			float k = 6.2831853 / G[i].z, a = G[i].w;
			float q = 0.55 / (k * a * 4.0);
			float ph = k * dot(d, p) - sqrt(9.8 * k) * 0.6 * t;
			float c = cos(ph), sn = sin(ph);
			disp += vec3(q * a * d.x * c, a * sn, q * a * d.y * c);
			nn -= vec3(d.x * k * a * c, q * k * a * sn, d.y * k * a * c);
		}
		wp.xyz += disp;
		n = normalize(nn);
	}
	wPos = wp.xyz;
	wNrm = n;
	gl_Position = sc.proj * sc.view * wp;
}
