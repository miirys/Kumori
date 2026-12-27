// The picture at a quarter of its size: brightness from 0 to 1, and colour as it came.
void main()
{
    vec2 p = at * WHOLE, o = detail.xy;
    float sum = bright(p + o) + bright(p - o) + bright(p + vec2(o.x, -o.y)) + bright(p + vec2(-o.x, o.y));
    color = vec4(sum * 0.25 * level.x + level.y, hue(p + chromaShift), 1.0);
}
