"""Rebuild the tetrahedron samples with Python 3.10+ or pass --check to verify them."""

import sys
from itertools import combinations
from math import cos, dist, pi, sin
from pathlib import Path


OUTPUT = Path(__file__).resolve().parents[1] / "assets" / "meshes"


def determinant(a, b, c, d):
    x, y, z = (u - v for u, v in zip(b, a))
    p, q, r = (u - v for u, v in zip(c, a))
    i, j, k = (u - v for u, v in zip(d, a))
    return x * (q*k - r*j) - y * (p*k - r*i) + z * (p*j - q*i)


def sweep(layers, faces, reverse):
    """Order each prism by shared vertex IDs to match adjacent face diagonals.

    Lower IDs connect to the upper copies of higher IDs. Reversing this order
    for a whole layer changes the bias without leaving cracks between prisms.
    """
    points = [tuple(round(x, 10) or 0.0 for x in p) for layer in layers for p in layer]
    cells = []
    n = len(layers[0])
    for level in range(len(layers) - 1):
        for face in faces:
            a, b, c = [i + level*n for i in sorted(face, reverse=reverse(level))]
            for tet in ((a, b, c, c+n), (a, b, c+n, b+n), (a, a+n, b+n, c+n)):
                if determinant(*(points[i] for i in tet)) < 0:
                    tet = (tet[1], tet[0], *tet[2:])
                cells.append(tet)
    return points, cells


def bellows():
    # A solid disk with two concentric rings. The inner ring has half as many
    # points as the outer rim to keep angular and radial edge lengths similar.
    disk = [(0, 0)]
    for count, radius in ((8, 0.48), (16, 1.0)):
        for i in range(count):
            t = 2*pi*i/count
            disk.append((radius*cos(t), radius*sin(t)))
    faces = []
    for i in range(8):
        a, b = 1+i, 1+(i+1)%8
        p, q, r = 9+2*i, 10+2*i, 9+(2*i+2)%16
        faces.extend(((0,a,b), (a,p,q), (a,q,b), (b,q,r)))
    half = [(0, 0.48), (0.075, 0.52), (0.18, 0.38), (0.285, 0.50), (0.395, 0.38)]
    profile = half + [(0.5, 0.50)] + [(1-y, r) for y, r in reversed(half)]
    layers = [[(r*x, y, r*z) for x, z in disk] for y, r in profile]
    # Diagonals go from the wider layer's inner ring to the narrower rim.
    return sweep(layers, faces, lambda i: profile[i][1] < profile[i+1][1])


def arch():
    # Sweep a ribbon from one foot across the semicircular vault to the other
    # foot. Round both tunnel mouths with a narrow bevel on the end sections.
    def section(z, bevel):
        vertices = []
        for s in range(-3, 12):
            for j in range(3):
                mix = j / 2
                radius = 0.30 + 0.32*mix + (1-2*mix)*bevel
                if s < 0 or s > 8:
                    y = (s+3 if s < 0 else 11-s) * 0.4/3
                    x = (1 if s < 0 else -1) * radius
                else:
                    angle = s*pi/8
                    x = radius*cos(angle)
                    y = 0.4 + (radius + 0.04*mix)*sin(angle)
                    if j == 2 and 3 <= s <= 5:
                        y = 1 - bevel
                vertices.append((x, y, z))
        return vertices

    faces = []
    for i in range(14):
        for j in range(2):
            a = 3*i+j
            b, c, d = a+1, a+3, a+4
            faces.extend(((a,b,c), (b,c,d)) if i < 7 else ((a,b,d), (a,c,d)))
    layers = [section(0.18*i, 0.035 if abs(i) == 2 else 0) for i in range(-2, 3)]
    return sweep(layers, faces, lambda i: i % 2 == 1)


def gear():
    # Each tooth has a flat top, two chamfered corners and tapered flanks.
    # Keep the inner rings coarser so the bore stays round without fine slivers.
    def section(y):
        bevel = 0.04 if y in (0, 1) else 0
        vertices = []
        for radius in (0.30+bevel, 0.48):
            for i in range(16):
                angle = i*pi/8
                vertices.append((radius*cos(angle), y, radius*sin(angle)))
        tooth = [(4.5, 0.80), (10.0, 0.75), (14.5, 0.635)]
        outline = [(-a, r) for a, r in reversed(tooth)] + tooth
        for i in range(8):
            for degrees, radius in outline:
                angle = i*pi/4 + degrees*pi/180
                radius -= bevel
                vertices.append((radius*cos(angle), y, radius*sin(angle)))
        return vertices

    faces = []
    for i in range(16):
        a, b = i, (i+1)%16
        faces.extend(((a,b,a+16), (b,b+16,a+16)))
    for i in range(8):
        center = 16+2*i
        a, b, c, d, e, f = range(32+6*i, 38+6*i)
        faces.extend(((center,a,b), (center,b,c), (center,c,d), (center,d,e), (center,e,f)))
        other, next_tooth = 16+(2*i+2)%16, 32+(6*i+6)%48
        faces.extend(((center,f,center+1), (center+1,f,next_tooth),
                      (center+1,next_tooth,other)))
    layers = [section(y) for y in (0, 0.16, 0.38, 0.62, 0.84, 1)]
    return sweep(layers, faces, lambda i: i % 2 == 0)


def validate(points, cells, expected_euler):
    """Check the actual rounded coordinates, oriented faces and connectivity."""
    if len(set(points)) != len(points):
        raise ValueError("Repeated vertices")
    if min(y for x,y,z in points) != 0 or max(y for x,y,z in points) != 1:
        raise ValueError("Expected a unit-height model")
    sides = {}
    graph = [[] for _ in cells]
    volume, quality = 0.0, 1.0
    for i, tet in enumerate(cells):
        vertices = [points[k] for k in tet]
        v = determinant(*vertices)/6
        if v <= 0:
            raise ValueError(f"Degenerate or flipped tetrahedron {i}")
        volume += v
        # Mean ratio quality. A regular tetrahedron has value 1.
        q = 12 * (3*v)**(2/3) / sum(dist(a,b)**2 for a,b in combinations(vertices, 2))
        quality = min(q, quality)
        a, b, c, d = tet
        for face in ((a,b,d), (a,d,c), (a,c,b), (b,c,d)):
            key = tuple(sorted(face))
            parity = sum(u > v for u, v in combinations(face, 2)) % 2
            if key in sides:
                other, prev = sides[key]
                if prev in (parity, None):
                    raise ValueError(f"Inconsistent shared triangle {key}")
                graph[i].append(other)
                graph[other].append(i)
                sides[key] = (other, None)
            else:
                sides[key] = (i, parity)
    visited, queue = set(), [0]
    while queue:
        i = queue.pop()
        if i not in visited:
            visited.add(i)
            queue.extend(graph[i])
    if len(visited) != len(cells) or len({i for t in cells for i in t}) != len(points):
        raise ValueError("Disconnected tetrahedra or isolated vertices")
    edges = {}
    boundary = [f for f, (_, side) in sides.items() if side is not None]
    for face in boundary:
        for edge in combinations(face, 2):
            edges[edge] = edges.get(edge, 0) + 1
    if set(edges.values()) != {2}:
        raise ValueError("Surface is not closed")
    boundary_nodes = {i for face in boundary for i in face}
    if len(boundary_nodes) - len(edges) + len(boundary) != expected_euler:
        raise ValueError("Unexpected surface topology")
    if quality < 0.4:
        raise ValueError("Mean ratio below 0.4")
    print(f"{len(points)} vertices, {len(cells)} tetrahedra, {len(boundary)} boundary faces, "
          f"volume {volume:.6f}, minimum quality {quality:.3f}, "
          f"bottom/top {sum(y==0 for x,y,z in points)}/{sum(y==1 for x,y,z in points)}")


def write_model(shape, check):
    points, cells = shape()
    path = OUTPUT / (shape.__name__ + ".mesh")
    print(path.name, end="  ")
    # The vertical bore gives the gear a genus-one boundary. The open arch
    # and the bellows are each homeomorphic to a solid ball.
    validate(points, cells, 0 if shape is gear else 2)
    lines = ["MeshVersionFormatted 1", "Dimension 3", "", "Vertices", str(len(points))]
    lines += [f"{x:.10g} {y:.10g} {z:.10g} 0" for x, y, z in points]
    lines += ["", "Tetrahedra", str(len(cells))]
    lines += [f"{a+1} {b+1} {c+1} {d+1} 1" for a, b, c, d in cells]
    lines += ["", "End"]
    data = "\n".join(lines) + "\n"
    if check:
        if path.read_text(encoding="ascii") != data:
            raise ValueError(f"Sample differs from generator output: {path.name}")
    else:
        path.write_text(data, encoding="ascii", newline="\n")


if __name__ == "__main__":
    if sys.argv[1:] not in ([], ["--check"]):
        raise SystemExit("Usage: python tools/generate_models.py [--check]")
    check_only = sys.argv[1:] == ["--check"]
    if not check_only:
        OUTPUT.mkdir(parents=True, exist_ok=True)
    for model in (bellows, arch, gear):
        write_model(model, check_only)
