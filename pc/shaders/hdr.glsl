// Between HDR10 (PQ and BT.2020) and what everything else is drawn in, which has a gamma of 2.2, like
// the system takes it, and BT.709. White is at 203 nits, where the system puts it. Colours past what
// BT.709 has come out under 0, and light brighter than white over 1.
vec3 fromPq(vec3 c)
{
    vec3 v = pow(c, vec3(1.0 / 78.84375));
    vec3 l = pow(max(v - 0.8359375, 0.0) / (18.8515625 - 18.6875 * v), vec3(1.0 / 0.1593017578125)) * (10000.0 / 203.0);
    l = vec3(dot(l, vec3(1.660491, -0.587641, -0.072850)), dot(l, vec3(-0.124550, 1.132900, -0.008349)), dot(l, vec3(-0.018151, -0.100579, 1.118730)));
    return sign(l) * pow(abs(l), vec3(1.0 / 2.2));
}

vec3 toPq(vec3 c)
{
    vec3 l = sign(c) * pow(abs(c), vec3(2.2));
    l = vec3(dot(l, vec3(0.627404, 0.329283, 0.043313)), dot(l, vec3(0.069097, 0.919540, 0.011362)), dot(l, vec3(0.016391, 0.088013, 0.895595)));
    vec3 v = pow(clamp(l * (203.0 / 10000.0), 0.0, 1.0), vec3(0.1593017578125));
    return pow((0.8359375 + 18.8515625 * v) / (1.0 + 18.6875 * v), vec3(78.84375));
}
