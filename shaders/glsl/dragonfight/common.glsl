layout(set = 0, binding = 0) uniform Scene {
	mat4 proj;
	mat4 view;
	vec4 lightDir;   // xyz: toward the sun
	vec4 camPos;
	vec4 skyTop;
	vec4 skyBot;
	vec4 ground;     // hemisphere ground colour
	vec4 sunCol;     // rgb, w: hemisphere strength
	vec4 fogCol;     // rgb, w: max fog
	vec4 misc;       // x: time, y: fog near, z: fog far, w: 1 = write gamma ourselves
	vec4 sunScreen;  // xy: sun in NDC, z: glow size
} sc;

vec3 shade(vec3 base, vec3 n, vec3 p, float gloss)
{
	vec3 L = normalize(sc.lightDir.xyz);
	vec3 V = normalize(sc.camPos.xyz - p);
	float diff = max(dot(n, L), 0.0);
	vec3 hemi = mix(sc.ground.rgb, sc.skyTop.rgb, n.y * 0.5 + 0.5) * sc.sunCol.w;
	vec3 H = normalize(L + V);
	float spec = pow(max(dot(n, H), 0.0), mix(12.0, 120.0, gloss)) * gloss * 1.4;
	float rim = pow(1.0 - max(dot(n, V), 0.0), 3.0) * 0.22;
	return base * (hemi + sc.sunCol.rgb * diff) + sc.sunCol.rgb * spec + sc.skyBot.rgb * rim;
}

vec3 fogged(vec3 c, vec3 p)
{
	float d = length(sc.camPos.xyz - p);
	float f = clamp((d - sc.misc.y) / (sc.misc.z - sc.misc.y), 0.0, 1.0) * sc.fogCol.w;
	return mix(c, sc.fogCol.rgb, f);
}

vec4 finish(vec3 c, float a)
{
	c = c / (1.0 + c * 0.12);                       // soft highlight roll-off
	if (sc.misc.w > 0.5) c = pow(max(c, vec3(0.0)), vec3(1.0 / 2.2));
	return vec4(c, a);
}
