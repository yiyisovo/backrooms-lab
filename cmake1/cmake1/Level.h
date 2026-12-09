#ifndef LEVEL_H
#define LEVEL_H

// Procedural "backrooms" level generator.
// - Randomised DFS maze (thick walls) => many corridors, corners and branches.
// - Continuous C0 heightfield floor => flat areas + up/down ramps, no gaps.
// - Watertight geometry: every open->solid edge is sealed, so the player can
//   never fall out of the world, clip the ceiling, or enter solid geometry.
// - All geometry is generated as vertex data (no external assets).

#include <vector>
#include <random>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <glm/glm.hpp>

#define MAX_LIGHTS 12

struct SceneLight
{
    glm::vec3 pos;
    glm::vec3 color;
    float     base;      // steady intensity
    int       flicker;   // 0 = steady, 1 = gentle flicker, 2 = dying light
    float     seed;
};

class Level
{
public:
    // ---- world constants ----
    float CS     = 3.2f;   // cell size (world units)
    float ROOM_H = 2.95f;  // floor -> ceiling
    float EYE    = 1.62f;  // camera eye height
    float STEP   = 0.62f;  // height per level step

    int  NX = 0, NZ = 0;   // cell counts
    int  NW = 0, NH = 0;   // node counts (odd grid)
    float worldW = 0, worldH = 0;

    std::vector<unsigned char> open;   // NX*NZ, 1 = walkable
    std::vector<float>         cellH;  // floor height of each open cell
    std::vector<float>         VH;     // (NX+1)*(NZ+1) vertex heights

    // scene mesh: interleaved pos(3) normal(3) material(1)
    std::vector<float>         vertices;
    std::vector<unsigned int>  indices;

    // minimap mesh: interleaved pos(2) color(3)
    std::vector<float>         mmVerts;
    std::vector<unsigned int>  mmIndices;

    std::vector<SceneLight>    lights;
    glm::vec3                  spawn;

    // ---- indexing helpers ----
    int  cellIdx(int i, int j) const { return j * NX + i; }
    int  vertIdx (int ci, int cj) const { return cj * (NX + 1) + ci; }

    bool inCell(int i, int j) const { return i >= 0 && j >= 0 && i < NX && j < NZ; }
    bool isOpen(int i, int j) const { return inCell(i, j) && open[cellIdx(i, j)] != 0; }

    // ---- public API ----
    void generate(unsigned seed)
    {
        std::mt19937 rng(seed);

        NW = 8; NH = 8;                       // node grid
        NX = 2 * NW + 1; NZ = 2 * NH + 1;     // cell grid (17 x 17)
        worldW = NX * CS; worldH = NZ * CS;

        open.assign(NX * NZ, 0);
        cellH.assign(NX * NZ, 0.0f);
        VH.assign((NX + 1) * (NZ + 1), 0.0f);

        carveMaze(rng);
        addLoops(rng);
        assignHeights(rng);
        buildVertexHeights();
        buildMesh(rng);
        buildMinimap();
    }

    // world -> cell
    void worldToCell(float x, float z, int& i, int& j) const
    {
        i = (int)std::floor(x / CS);
        j = (int)std::floor(z / CS);
    }

    bool isSolid(float x, float z) const
    {
        int i, j; worldToCell(x, z, i, j);
        if (!inCell(i, j)) return true;       // outside the world is solid
        return open[cellIdx(i, j)] == 0;
    }

    // continuous floor height at any world position (bilinear over vertices)
    float floorHeight(float x, float z) const
    {
        int i, j; worldToCell(x, z, i, j);
        i = std::max(0, std::min(NX - 1, i));
        j = std::max(0, std::min(NZ - 1, j));
        float u = (x - i * CS) / CS;
        float v = (z - j * CS) / CS;
        float h00 = VH[vertIdx(i, j)];
        float h10 = VH[vertIdx(i + 1, j)];
        float h01 = VH[vertIdx(i, j + 1)];
        float h11 = VH[vertIdx(i + 1, j + 1)];
        float a = h00 + (h10 - h00) * u;
        float b = h01 + (h11 - h01) * u;
        return a + (b - a) * v;
    }

    // circle-vs-wall collision: does a player of radius r at (x,z) hit a wall?
    bool collides(float x, float z, float r) const
    {
        return isSolid(x - r, z - r) || isSolid(x + r, z - r) ||
               isSolid(x + r, z + r) || isSolid(x - r, z + r);
    }

private:
    // ---- maze carving (randomised DFS over node grid) ----
    std::vector<unsigned char> visited;
    int nodeCellA = 0, nodeCellB = 0;   // start node cell coords

    void carveMaze(std::mt19937& rng)
    {
        visited.assign(NW * NH, 0);
        int sa = (int)(rng() % NW), sb = (int)(rng() % NH);
        nodeCellA = 2 * sa + 1; nodeCellB = 2 * sb + 1;

        // iterative DFS with a stack of (a,b)
        std::vector<std::pair<int,int>> st;
        st.push_back({ sa, sb });
        visited[sb * NW + sa] = 1;
        open[cellIdx(2 * sa + 1, 2 * sb + 1)] = 1;

        const int da[4] = { 1, -1, 0, 0 };
        const int db[4] = { 0, 0, 1, -1 };

        while (!st.empty())
        {
            auto cur = st.back();
            int a = cur.first, b = cur.second;

            // collect unvisited neighbours
            std::vector<int> opts;
            for (int k = 0; k < 4; k++)
            {
                int na = a + da[k], nb = b + db[k];
                if (na < 0 || nb < 0 || na >= NW || nb >= NH) continue;
                if (visited[nb * NW + na]) continue;
                opts.push_back(k);
            }
            if (opts.empty()) { st.pop_back(); continue; }

            int k = opts[rng() % opts.size()];
            int na = a + da[k], nb = b + db[k];
            // open the passage cell between (a,b) and (na,nb)
            int pi = (2 * a + 1 + 2 * na + 1) / 2;
            int pj = (2 * b + 1 + 2 * nb + 1) / 2;
            open[cellIdx(pi, pj)] = 1;
            open[cellIdx(2 * na + 1, 2 * nb + 1)] = 1;
            visited[nb * NW + na] = 1;
            st.push_back({ na, nb });
        }
    }

    // open a few extra passages to create loops (backrooms feel)
    void addLoops(std::mt19937& rng)
    {
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        for (int b = 0; b < NH; b++)
            for (int a = 0; a < NW; a++)
            {
                // horizontal passage to the east neighbour
                if (a + 1 < NW)
                {
                    int pi = 2 * a + 2, pj = 2 * b + 1;
                    if (open[cellIdx(pi, pj)] == 0 && u(rng) < 0.10f)
                        open[cellIdx(pi, pj)] = 1;
                }
                // vertical passage to the north neighbour
                if (b + 1 < NH)
                {
                    int pi = 2 * a + 1, pj = 2 * b + 2;
                    if (open[cellIdx(pi, pj)] == 0 && u(rng) < 0.10f)
                        open[cellIdx(pi, pj)] = 1;
                }
            }
        ensureBranch();
    }

    // guarantee at least one node with >=3 openings (a real branch)
    void ensureBranch()
    {
        auto degree = [&](int a, int b)
        {
            int d = 0;
            if (a + 1 < NW && open[cellIdx(2 * a + 2, 2 * b + 1)]) d++;
            if (a - 1 >= 0  && open[cellIdx(2 * a - 1, 2 * b + 1)]) d++;
            if (b + 1 < NH && open[cellIdx(2 * a + 1, 2 * b + 2)]) d++;
            if (b - 1 >= 0  && open[cellIdx(2 * a + 1, 2 * b - 1)]) d++;
            return d;
        };
        for (int b = 0; b < NH; b++)
            for (int a = 0; a < NW; a++)
                if (degree(a, b) >= 3) return;   // already branched

        // otherwise force one: find a degree-2 node with a closed neighbour
        for (int b = 0; b < NH; b++)
            for (int a = 0; a < NW; a++)
            {
                if (degree(a, b) != 2) continue;
                if (a + 1 < NW && !open[cellIdx(2 * a + 2, 2 * b + 1)]) { open[cellIdx(2 * a + 2, 2 * b + 1)] = 1; return; }
                if (b + 1 < NH && !open[cellIdx(2 * a + 1, 2 * b + 2)]) { open[cellIdx(2 * a + 1, 2 * b + 2)] = 1; return; }
            }
    }

    // ---- heights: random walk over the node connectivity graph ----
    void assignHeights(std::mt19937& rng)
    {
        std::vector<int> lvl(NW * NH, 0);
        std::vector<unsigned char> seen(NW * NH, 0);
        std::vector<std::pair<int,int>> q;
        int sa = (nodeCellA - 1) / 2, sb = (nodeCellB - 1) / 2;
        q.push_back({ sa, sb });
        seen[sb * NW + sa] = 1;
        lvl[sb * NW + sa] = 0;

        const int da[4] = { 1, -1, 0, 0 };
        const int db[4] = { 0, 0, 1, -1 };

        auto passageOpen = [&](int a, int b, int k) -> bool
        {
            int pi = 2 * a + 1 + da[k];
            int pj = 2 * b + 1 + db[k];
            return inCell(pi, pj) && open[cellIdx(pi, pj)] != 0;
        };

        for (size_t h = 0; h < q.size(); h++)
        {
            int a = q[h].first, b = q[h].second;
            int l = lvl[b * NW + a];
            for (int k = 0; k < 4; k++)
            {
                int na = a + da[k], nb = b + db[k];
                if (na < 0 || nb < 0 || na >= NW || nb >= NH) continue;
                if (seen[nb * NW + na]) continue;
                if (!passageOpen(a, b, k)) continue;
                // mostly flat, occasionally a step up/down
                int delta = 0;
                int roll = rng() % 10;
                if (roll == 0) delta = 1;
                else if (roll == 1) delta = -1;
                int nl = l + delta;
                nl = std::max(-2, std::min(2, nl));
                lvl[nb * NW + na] = nl;
                seen[nb * NW + na] = 1;
                q.push_back({ na, nb });
            }
        }

        // node cells
        for (int b = 0; b < NH; b++)
            for (int a = 0; a < NW; a++)
                cellH[cellIdx(2 * a + 1, 2 * b + 1)] = lvl[b * NW + a] * STEP;

        // passage cells = average of the two node neighbours along its axis
        for (int j = 0; j < NZ; j++)
            for (int i = 0; i < NX; i++)
            {
                if (!isOpen(i, j)) continue;
                if ((i % 2 == 1) && (j % 2 == 1)) continue;  // node cell already set
                float h;
                if (i % 2 == 0)  // horizontal passage
                    h = 0.5f * (cellH[cellIdx(i - 1, j)] + cellH[cellIdx(i + 1, j)]);
                else             // vertical passage
                    h = 0.5f * (cellH[cellIdx(i, j - 1)] + cellH[cellIdx(i, j + 1)]);
                cellH[cellIdx(i, j)] = h;
            }
    }

    // continuous vertex heights: average of the open cells touching each corner
    void buildVertexHeights()
    {
        for (int cj = 0; cj <= NZ; cj++)
            for (int ci = 0; ci <= NX; ci++)
            {
                float sum = 0; int n = 0;
                for (int dj = -1; dj <= 0; dj++)
                    for (int di = -1; di <= 0; di++)
                    {
                        int i = ci + di, j = cj + dj;
                        if (isOpen(i, j)) { sum += cellH[cellIdx(i, j)]; n++; }
                    }
                VH[vertIdx(ci, cj)] = (n > 0) ? (sum / n) : 0.0f;
            }
    }

    // ---- mesh ----
    unsigned int addV(float x, float y, float z, float nx, float ny, float nz, float m)
    {
        unsigned int id = (unsigned int)(vertices.size() / 7);
        vertices.push_back(x); vertices.push_back(y); vertices.push_back(z);
        vertices.push_back(nx); vertices.push_back(ny); vertices.push_back(nz);
        vertices.push_back(m);
        return id;
    }
    void quad(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d,
              float nx, float ny, float nz, float m)
    {
        unsigned int i0 = addV(a.x, a.y, a.z, nx, ny, nz, m);
        unsigned int i1 = addV(b.x, b.y, b.z, nx, ny, nz, m);
        unsigned int i2 = addV(c.x, c.y, c.z, nx, ny, nz, m);
        unsigned int i3 = addV(d.x, d.y, d.z, nx, ny, nz, m);
        indices.push_back(i0); indices.push_back(i1); indices.push_back(i2);
        indices.push_back(i0); indices.push_back(i2); indices.push_back(i3);
    }

    void buildMesh(std::mt19937& rng)
    {
        vertices.clear(); indices.clear(); lights.clear();

        for (int j = 0; j < NZ; j++)
            for (int i = 0; i < NX; i++)
            {
                if (!isOpen(i, j)) continue;
                float x0 = i * CS, x1 = (i + 1) * CS;
                float z0 = j * CS, z1 = (j + 1) * CS;
                float h00 = VH[vertIdx(i, j)],     h10 = VH[vertIdx(i + 1, j)];
                float h01 = VH[vertIdx(i, j + 1)], h11 = VH[vertIdx(i + 1, j + 1)];

                // floor (carpet, material 1)
                quad({ x0, h00, z0 }, { x1, h10, z0 }, { x1, h11, z1 }, { x0, h01, z1 },
                     0, 1, 0, 1.0f);
                // ceiling (tiles, material 2)
                quad({ x0, h00 + ROOM_H, z0 }, { x0, h01 + ROOM_H, z1 },
                     { x1, h11 + ROOM_H, z1 }, { x1, h10 + ROOM_H, z0 },
                     0, -1, 0, 2.0f);

                // walls where the neighbour is solid / out of bounds (material 0)
                if (!isOpen(i - 1, j)) // west
                    quad({ x0, h00, z0 }, { x0, h01, z1 },
                         { x0, h01 + ROOM_H, z1 }, { x0, h00 + ROOM_H, z0 },
                         1, 0, 0, 0.0f);
                if (!isOpen(i + 1, j)) // east
                    quad({ x1, h11, z1 }, { x1, h10, z0 },
                         { x1, h10 + ROOM_H, z0 }, { x1, h11 + ROOM_H, z1 },
                         -1, 0, 0, 0.0f);
                if (!isOpen(i, j - 1)) // south
                    quad({ x1, h10, z0 }, { x0, h00, z0 },
                         { x0, h00 + ROOM_H, z0 }, { x1, h10 + ROOM_H, z0 },
                         0, 0, 1, 0.0f);
                if (!isOpen(i, j + 1)) // north
                    quad({ x0, h01, z1 }, { x1, h11, z1 },
                         { x1, h11 + ROOM_H, z1 }, { x0, h01 + ROOM_H, z1 },
                         0, 0, -1, 0.0f);
            }

        // ---- fluorescent lights on ceiling of node cells ----
        std::vector<std::pair<int,int>> cand;
        for (int b = 0; b < NH; b++)
            for (int a = 0; a < NW; a++)
                cand.push_back({ 2 * a + 1, 2 * b + 1 });
        std::shuffle(cand.begin(), cand.end(), rng);

        int want = std::min<int>(MAX_LIGHTS, std::max(2, (int)cand.size() / 5));
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        int placed = 0;
        for (auto& c : cand)
        {
            if (placed >= want) break;
            int i = c.first, j = c.second;
            if (!isOpen(i, j)) continue;
            float cx = (i + 0.5f) * CS, cz = (j + 0.5f) * CS;
            float fh = cellH[cellIdx(i, j)];
            float ly = fh + ROOM_H - 0.12f;

            SceneLight L;
            L.pos   = glm::vec3(cx, ly, cz);
            L.color = glm::vec3(1.0f, 0.99f, 0.90f);
            L.base  = 2.5f + 0.6f * u(rng);
            float fr = u(rng);
            L.flicker = (fr < 0.18f) ? 2 : (fr < 0.5f ? 1 : 0);
            L.seed    = u(rng) * 100.0f;
            lights.push_back(L);

            // visible emissive panel (material 3) just below the ceiling
            float hw = CS * 0.27f;
            float py = fh + ROOM_H - 0.03f;
            quad({ cx - hw, py, cz - hw }, { cx + hw, py, cz - hw },
                 { cx + hw, py, cz + hw }, { cx - hw, py, cz + hw },
                 0, -1, 0, 3.0f);
            placed++;
        }

        // spawn at the start node
        spawn = glm::vec3((nodeCellA + 0.5f) * CS, 0.0f, (nodeCellB + 0.5f) * CS);
        spawn.y = floorHeight(spawn.x, spawn.z) + EYE;
    }

    void buildMinimap()
    {
        mmVerts.clear(); mmIndices.clear();
        for (int j = 0; j < NZ; j++)
            for (int i = 0; i < NX; i++)
            {
                float x0 = i * CS, x1 = (i + 1) * CS;
                float z0 = j * CS, z1 = (j + 1) * CS;
                glm::vec3 col;
                if (!isOpen(i, j)) col = glm::vec3(0.10f, 0.10f, 0.12f);
                else
                {
                    bool isLight = false;
                    for (auto& L : lights)
                    {
                        int li = (int)std::floor(L.pos.x / CS);
                        int lj = (int)std::floor(L.pos.z / CS);
                        if (li == i && lj == j) { isLight = true; break; }
                    }
                    col = isLight ? glm::vec3(0.92f, 0.86f, 0.45f)
                                  : glm::vec3(0.40f, 0.38f, 0.25f);
                }
                unsigned int base = (unsigned int)(mmVerts.size() / 5);
                auto mv = [&](float x, float z)
                { mmVerts.push_back(x); mmVerts.push_back(z);
                  mmVerts.push_back(col.r); mmVerts.push_back(col.g); mmVerts.push_back(col.b); };
                mv(x0, z0); mv(x1, z0); mv(x1, z1); mv(x0, z1);
                mmIndices.push_back(base); mmIndices.push_back(base + 1); mmIndices.push_back(base + 2);
                mmIndices.push_back(base); mmIndices.push_back(base + 2); mmIndices.push_back(base + 3);
            }
    }
};

#endif

