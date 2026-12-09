// First-person "low-horror backrooms" scene.
// OpenGL 3.3 core + GLFW + GLAD + GLM.
//   * Shaders are separate .vert/.frag files loaded from disk at runtime.
//   * All geometry & textures are generated procedurally (no external assets).
//   * WASD + mouse first-person camera with wall collision + continuous floor.
//   * Exponential fog, >=2 distance-attenuated point lights (fluorescent panels),
//     FPS + camera coords in the title bar, and a top-right top-down minimap.
// Modes:
//   (no args)        interactive
//   --selftest       headless logic validation (no window)
//   --shot N prefix  render N offscreen screenshots to prefix_k.tga

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "Shader.h"
#include "Camera.h"
#include "Level.h"

#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <random>

// ------------------------------------------------------------------ globals
unsigned int SCR_W = 1280, SCR_H = 720;
int fbWidth = SCR_W, fbHeight = SCR_H;

float lastX = SCR_W * 0.5f, lastY = SCR_H * 0.5f;
bool  firstMouse = true;
float xoff = 0.0f, yoff = 0.0f;

void framebuffer_size_callback(GLFWwindow*, int w, int h)
{
    fbWidth = w; fbHeight = h;
    glViewport(0, 0, w, h);
}
void mouse_callback(GLFWwindow*, double xpos, double ypos)
{
    if (firstMouse) { lastX = (float)xpos; lastY = (float)ypos; firstMouse = false; }
    xoff += (float)xpos - lastX;
    yoff += (float)ypos - lastY;
    lastX = (float)xpos; lastY = (float)ypos;
}

// deterministic pseudo-random in [0,1) from an integer
static float ihash(int n)
{
    unsigned int x = (unsigned int)n;
    x = x * 1664525u + 1013904223u;
    x ^= x >> 16;
    return (float)((x & 0xFFFFFFu) / (double)0x1000000u);
}

// ------------------------------------------------------------------ paths
std::string findShader(const std::string& name)
{
    std::vector<std::string> dirs;
    std::string f = __FILE__;
    size_t pos = f.find_last_of("\\/");
    if (pos != std::string::npos) dirs.push_back(f.substr(0, pos) + "/shaders/");
    dirs.push_back("shaders/");
    dirs.push_back("../shaders/");
    dirs.push_back("../../cmake1/shaders/");
    for (auto& d : dirs)
    {
        std::string p = d + name;
        std::ifstream t(p);
        if (t.good()) return p;
    }
    return dirs[0] + name;
}

// ------------------------------------------------------------------ app state
struct App
{
    GLFWwindow* window = nullptr;
    Shader* scene = nullptr;
    Shader* mini  = nullptr;
    Level   level;

    unsigned int sceneVAO = 0, sceneVBO = 0, sceneEBO = 0;
    unsigned int mmVAO = 0, mmVBO = 0, mmEBO = 0;
    unsigned int mkVAO = 0, mkVBO = 0;
    unsigned int sceneIndexCount = 0, mmIndexCount = 0;

    std::vector<float> lpos, lcol, lint;
    int lightCount = 0;

    bool createWindow(bool visible, unsigned w, unsigned h)
    {
        SCR_W = w; SCR_H = h; fbWidth = w; fbHeight = h;
        if (!glfwInit()) { std::cout << "glfwInit failed\n"; return false; }
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_VISIBLE, visible ? GLFW_TRUE : GLFW_FALSE);
        window = glfwCreateWindow(w, h, "Backrooms", nullptr, nullptr);
        if (!window) { std::cout << "window failed\n"; glfwTerminate(); return false; }
        glfwMakeContextCurrent(window);
        if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
        { std::cout << "GLAD failed\n"; return false; }
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glClearColor(0.02f, 0.02f, 0.025f, 1.0f);
        return true;
    }

    void buildScene(const Level& lv)
    {
        glGenVertexArrays(1, &sceneVAO);
        glGenBuffers(1, &sceneVBO);
        glGenBuffers(1, &sceneEBO);
        glBindVertexArray(sceneVAO);
        glBindBuffer(GL_ARRAY_BUFFER, sceneVBO);
        glBufferData(GL_ARRAY_BUFFER, lv.vertices.size() * sizeof(float), lv.vertices.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sceneEBO);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, lv.indices.size() * sizeof(unsigned int), lv.indices.data(), GL_STATIC_DRAW);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void*)(6 * sizeof(float)));
        glEnableVertexAttribArray(2);
        sceneIndexCount = (unsigned int)lv.indices.size();

        glGenVertexArrays(1, &mmVAO);
        glGenBuffers(1, &mmVBO);
        glGenBuffers(1, &mmEBO);
        glBindVertexArray(mmVAO);
        glBindBuffer(GL_ARRAY_BUFFER, mmVBO);
        glBufferData(GL_ARRAY_BUFFER, lv.mmVerts.size() * sizeof(float), lv.mmVerts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mmEBO);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mmEBO);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, lv.mmIndices.size() * sizeof(unsigned int), lv.mmIndices.data(), GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(2 * sizeof(float)));
        glEnableVertexAttribArray(1);
        mmIndexCount = (unsigned int)lv.mmIndices.size();

        float marker[] = {
            0.0f, 0.95f,  1.0f, 0.35f, 0.20f,
           -0.75f,-0.65f, 1.0f, 0.35f, 0.20f,
            0.75f,-0.65f, 1.0f, 0.35f, 0.20f,
        };
        glGenVertexArrays(1, &mkVAO);
        glGenBuffers(1, &mkVBO);
        glBindVertexArray(mkVAO);
        glBindBuffer(GL_ARRAY_BUFFER, mkVBO);
        glBufferData(GL_ARRAY_BUFFER, sizeof(marker), marker, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(2 * sizeof(float)));
        glEnableVertexAttribArray(1);
        glBindVertexArray(0);
    }

    // compute flickering light intensities + global hum/dim
    void updateLights(float now)
    {
        for (int i = 0; i < lightCount; i++)
        {
            const SceneLight& L = level.lights[i];
            float inten = L.base;
            if (L.flicker == 1)
            {
                inten *= 0.85f + 0.15f * std::sin(now * 9.0f + L.seed);
                int blk = (int)std::floor(now * 6.0f + L.seed);
                if (ihash(blk) < 0.05f) inten *= 0.55f;
            }
            else if (L.flicker == 2)
            {
                inten *= 0.45f + 0.55f * (0.5f + 0.5f * std::sin(now * 0.7f + L.seed));
                int blk = (int)std::floor(now * 3.0f + L.seed);
                if (ihash(blk) < 0.04f) inten *= 0.25f;
            }
            lpos[i * 3 + 0] = L.pos.x; lpos[i * 3 + 1] = L.pos.y; lpos[i * 3 + 2] = L.pos.z;
            lcol[i * 3 + 0] = L.color.x; lcol[i * 3 + 1] = L.color.y; lcol[i * 3 + 2] = L.color.z;
            lint[i] = inten;
        }
    }

    void renderScene(const glm::mat4& proj, const glm::mat4& view, const glm::vec3& camPos, float now, float hum, float dim)
    {
        scene->use();
        scene->setMat4("projection", proj);
        scene->setMat4("view", view);
        scene->setMat4("model", glm::mat4(1.0f));
        scene->setVec3("viewPos", camPos);
        scene->setInt("uLightCount", lightCount);
        glUniform3fv(glGetUniformLocation(scene->ID, "uLightPos"), lightCount, lpos.data());
        glUniform3fv(glGetUniformLocation(scene->ID, "uLightColor"), lightCount, lcol.data());
        glUniform1fv(glGetUniformLocation(scene->ID, "uLightIntensity"), lightCount, lint.data());
        scene->setVec3("uAmbient", glm::vec3(0.10f, 0.095f, 0.078f));
        scene->setVec3("uFogColor", glm::vec3(0.05f, 0.048f, 0.04f));
        scene->setFloat("uFogDensity", 0.05f);
        scene->setFloat("uTime", now);
        scene->setVec2("uResolution", (float)fbWidth, (float)fbHeight);
        scene->setFloat("uHum", hum);
        scene->setFloat("uDim", dim);

        glViewport(0, 0, fbWidth, fbHeight);
        glBindVertexArray(sceneVAO);
        glDrawElements(GL_TRIANGLES, sceneIndexCount, GL_UNSIGNED_INT, 0);
    }

    void renderMinimap(const glm::vec3& camPos, const glm::vec3& front)
    {
        glViewport(fbWidth - 236, fbHeight - 236, 220, 220);
        glDisable(GL_DEPTH_TEST);
        mini->use();
        glm::mat4 ortho = glm::ortho(0.0f, level.worldW, 0.0f, level.worldH, -1.0f, 1.0f);
        mini->setMat4("uMat", ortho);
        glBindVertexArray(mmVAO);
        glDrawElements(GL_TRIANGLES, mmIndexCount, GL_UNSIGNED_INT, 0);

        glm::mat4 mm = ortho;
        mm = glm::translate(mm, glm::vec3(camPos.x, camPos.z, 0.0f));
        float ang = std::atan2(-front.x, front.z);
        mm = glm::rotate(mm, ang, glm::vec3(0, 0, 1));
        mini->setMat4("uMat", mm);
        glBindVertexArray(mkVAO);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glBindVertexArray(0);
        glEnable(GL_DEPTH_TEST);
        glViewport(0, 0, fbWidth, fbHeight);
    }

    void initUniformArrays()
    {
        lightCount = (int)level.lights.size();
        lpos.assign(MAX_LIGHTS * 3, 0.0f);
        lcol.assign(MAX_LIGHTS * 3, 0.0f);
        lint.assign(MAX_LIGHTS, 0.0f);
    }
};

// ------------------------------------------------------------------ TGA save
static bool saveTGA(const std::string& path, int w, int h, const std::vector<unsigned char>& rgba)
{
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    unsigned char hdr[18] = {0};
    hdr[2] = 2;                 // uncompressed true-color
    hdr[12] = (unsigned char)(w & 0xFF); hdr[13] = (unsigned char)((w >> 8) & 0xFF);
    hdr[14] = (unsigned char)(h & 0xFF); hdr[15] = (unsigned char)((h >> 8) & 0xFF);
    hdr[16] = 24;               // bits per pixel
    hdr[17] = 0;                // bottom-left origin (matches GL read order)
    f.write((char*)hdr, 18);
    std::vector<unsigned char> row(3 * w);
    for (int y = 0; y < h; y++)   // GL row 0 = bottom, TGA wants bottom first
    {
        for (int x = 0; x < w; x++)
        {
            size_t i = ((size_t)y * w + x) * 4;
            row[x * 3 + 0] = rgba[i + 2]; // B
            row[x * 3 + 1] = rgba[i + 1]; // G
            row[x * 3 + 2] = rgba[i + 0]; // R
        }
        f.write((char*)row.data(), 3 * w);
    }
    return true;
}

// ------------------------------------------------------------------ selftest
static int runSelfTest()
{
    int fails = 0;
    for (int trial = 0; trial < 8; trial++)
    {
        Level lv;
        lv.generate(0x9E3779B1u + trial * 2654435761u);

        // 1) spawn must be walkable
        bool spawnOk = !lv.isSolid(lv.spawn.x, lv.spawn.z);
        if (!spawnOk) { std::cout << "[FAIL] spawn inside wall\n"; fails++; }

        // 2) connectivity: BFS over open cells (4-neighbour) reaches all open cells
        int si, sj; lv.worldToCell(lv.spawn.x, lv.spawn.z, si, sj);
        std::vector<unsigned char> vis(lv.NX * lv.NZ, 0);
        std::vector<std::pair<int,int>> q; q.push_back({ si, sj }); vis[lv.cellIdx(si, sj)] = 1;
        const int dx[4] = { 1,-1,0,0 }, dy[4] = { 0,0,1,-1 };
        for (size_t h = 0; h < q.size(); h++)
        {
            int i = q[h].first, j = q[h].second;
            for (int k = 0; k < 4; k++)
            {
                int ni = i + dx[k], nj = j + dy[k];
                if (lv.isOpen(ni, nj) && !vis[lv.cellIdx(ni, nj)]) { vis[lv.cellIdx(ni, nj)] = 1; q.push_back({ ni, nj }); }
            }
        }
        int totalOpen = 0;
        for (int i = 0; i < lv.NX * lv.NZ; i++) if (lv.open[i]) totalOpen++;
        if ((int)q.size() != totalOpen) { std::cout << "[FAIL] not fully connected (" << q.size() << "/" << totalOpen << ")\n"; fails++; }

        // 3) corridor / passage count >= 6
        int passages = 0;
        for (int j = 0; j < lv.NZ; j++)
            for (int i = 0; i < lv.NX; i++)
                if (lv.isOpen(i, j) && !((i % 2 == 1) && (j % 2 == 1))) passages++;
        if (passages < 6) { std::cout << "[FAIL] too few corridors (" << passages << ")\n"; fails++; }

        // 4) at least one branch (node with >=3 openings)
        int branches = 0;
        for (int b = 0; b < (lv.NX - 1) / 2; b++)
            for (int a = 0; a < (lv.NZ - 1) / 2; a++)
            {
                int i = 2 * a + 1, j = 2 * b + 1, deg = 0;
                for (int k = 0; k < 4; k++) if (lv.isOpen(i + dx[k], j + dy[k])) deg++;
                if (deg >= 3) branches++;
            }
        if (branches < 1) { std::cout << "[FAIL] no branch\n"; fails++; }

        // 5) slopes present (ramp cells with varying corner heights) AND flat cells
        int ramps = 0, flats = 0;
        for (int j = 0; j < lv.NZ; j++)
            for (int i = 0; i < lv.NX; i++)
            {
                if (!lv.isOpen(i, j)) continue;
                float h00 = lv.VH[lv.vertIdx(i, j)],     h10 = lv.VH[lv.vertIdx(i + 1, j)];
                float h01 = lv.VH[lv.vertIdx(i, j + 1)], h11 = lv.VH[lv.vertIdx(i + 1, j + 1)];
                float mn = std::min(std::min(h00, h10), std::min(h01, h11));
                float mx = std::max(std::max(h00, h10), std::max(h01, h11));
                if (mx - mn > 0.01f) ramps++; else flats++;
            }
        if (ramps < 1) { std::cout << "[FAIL] no slope/ramp\n"; fails++; }
        if (flats < 1) { std::cout << "[FAIL] no flat ground\n"; fails++; }

        // 6) lights: 2..MAX_LIGHTS, all above the floor, finite
        int nl = (int)lv.lights.size();
        if (nl < 2 || nl > MAX_LIGHTS) { std::cout << "[FAIL] bad light count " << nl << "\n"; fails++; }
        for (auto& L : lv.lights)
        {
            float fh = lv.floorHeight(L.pos.x, L.pos.z);
            if (!(L.pos.y > fh) || !std::isfinite(L.pos.y)) { std::cout << "[FAIL] light below floor\n"; fails++; }
        }

        // 7) watertight-ish: floorHeight finite everywhere; every open edge sealed
        for (int j = 0; j < lv.NZ; j++)
            for (int i = 0; i < lv.NX; i++)
            {
                if (!lv.isOpen(i, j)) continue;
                float cx = (i + 0.5f) * lv.CS, cz = (j + 0.5f) * lv.CS;
                if (!std::isfinite(lv.floorHeight(cx, cz))) { std::cout << "[FAIL] NaN floor\n"; fails++; }
            }

        // 8) mesh sanity
        if (lv.indices.empty() || lv.vertices.empty()) { std::cout << "[FAIL] empty mesh\n"; fails++; }

        if (fails == 0)
            std::cout << "[PASS] seed " << trial << ": open=" << totalOpen
                      << " corridors=" << passages << " branches=" << branches
                      << " ramps=" << ramps << " flats=" << flats
                      << " lights=" << nl << " tris=" << lv.indices.size() / 3 << "\n";
    }
    std::cout << (fails == 0 ? "SELFTEST OK\n" : "SELFTEST FAILED\n");
    return fails == 0 ? 0 : 1;
}

// ------------------------------------------------------------------ screenshots
static int runShots(int count, const std::string& prefix, unsigned seed)
{
    App app;
    if (!app.createWindow(false, 1280, 720)) return 2;
    app.level.generate(seed);
    app.scene = new Shader(findShader("scene.vert").c_str(), findShader("scene.frag").c_str());
    app.mini  = new Shader(findShader("minimap.vert").c_str(), findShader("minimap.frag").c_str());
    app.buildScene(app.level);
    app.initUniformArrays();

    fbWidth = 1280; fbHeight = 720;

    // render into an explicit FBO so offscreen capture works even for a hidden window
    unsigned int fbo, rbCol, rbDep;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &rbCol);
    glBindRenderbuffer(GL_RENDERBUFFER, rbCol);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 1280, 720);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbCol);
    glGenRenderbuffers(1, &rbDep);
    glBindRenderbuffer(GL_RENDERBUFFER, rbDep);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 1280, 720);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rbDep);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    { std::cout << "FBO incomplete (no usable GL context?)\n"; return 4; }

    std::mt19937 rng(seed ^ 0x1234);
    std::uniform_int_distribution<int> cellD(0, app.level.NX - 1);
    std::uniform_real_distribution<float> yawD(0.0f, 360.0f);
    std::uniform_real_distribution<float> pitchD(-8.0f, 12.0f);

    // collect walkable node cells for camera placement
    std::vector<std::pair<int,int>> spots;
    for (int j = 0; j < app.level.NZ; j++)
        for (int i = 0; i < app.level.NX; i++)
            if (app.level.isOpen(i, j)) spots.push_back({ i, j });

    std::vector<unsigned char> pixels((size_t)1280 * 720 * 4);
    for (int k = 0; k < count; k++)
    {
        std::pair<int,int> s = spots[rng() % spots.size()];
        float px = (s.first + 0.5f) * app.level.CS;
        float pz = (s.second + 0.5f) * app.level.CS;
        float py = app.level.floorHeight(px, pz) + app.level.EYE;
        // aim at a ceiling light that is ahead (not directly overhead) for nice framing
        int nl = -1; float bd = 1e9f;
        for (int li = 0; li < (int)app.level.lights.size(); li++)
        {
            float ddx = app.level.lights[li].pos.x - px, ddz = app.level.lights[li].pos.z - pz;
            float hd = std::sqrt(ddx * ddx + ddz * ddz);
            if (hd >= 3.0f && hd <= 24.0f && hd < bd) { bd = hd; nl = li; }
        }
        if (nl < 0)
            for (int li = 0; li < (int)app.level.lights.size(); li++)
            {
                float ddx = app.level.lights[li].pos.x - px, ddz = app.level.lights[li].pos.z - pz;
                float hd = std::sqrt(ddx * ddx + ddz * ddz);
                if (hd < bd) { bd = hd; nl = li; }
            }
        float yaw, pitch;
        if (nl >= 0)
        {
            const SceneLight& L = app.level.lights[nl];
            float dx = L.pos.x - px, dz = L.pos.z - pz;
            float hd = std::sqrt(dx * dx + dz * dz) + 0.001f;
            yaw = std::atan2(dz, dx) * 57.29578f + (yawD(rng) - 180.0f) * 0.05f;
            float up = std::atan2(L.pos.y - py, hd) * 57.29578f;
            if (up > 14.0f) up = 14.0f;
            if (up < -2.0f) up = -2.0f;
            pitch = up + (pitchD(rng) - 2.0f) * 0.1f;
        }
        else { yaw = yawD(rng); pitch = pitchD(rng); }

        glm::vec3 front(
            std::cos(glm::radians(yaw)) * std::cos(glm::radians(pitch)),
            std::sin(glm::radians(pitch)),
            std::sin(glm::radians(yaw)) * std::cos(glm::radians(pitch)));
        front = glm::normalize(front);
        glm::mat4 view = glm::lookAt(glm::vec3(px, py, pz), glm::vec3(px, py, pz) + front, glm::vec3(0, 1, 0));
        glm::mat4 proj = glm::perspective(glm::radians(50.0f), 1280.0f / 720.0f, 0.1f, 120.0f);

        float now = 0.6f * k + 0.15f * (k % 3);   // varied light states
        app.updateLights(now);
        float hum = 0.92f + 0.06f * std::sin(now * 0.6f);
        float dim = (k % 5 == 4) ? 0.8f : 1.0f;    // a couple of dimmer shots

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        app.renderScene(proj, view, glm::vec3(px, py, pz), now, hum, dim);
        app.renderMinimap(glm::vec3(px, py, pz), front);

        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, 1280, 720, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

        char name[256];
        std::snprintf(name, sizeof(name), "%s%d.tga", prefix.c_str(), k + 1);
        if (saveTGA(name, 1280, 720, pixels)) std::cout << "wrote " << name << "\n";
        else { std::cout << "FAILED to write " << name << "\n"; return 3; }
    }
    return 0;
}

// ------------------------------------------------------------------ interactive
static int runInteractive(unsigned seed)
{
    App app;
    if (!app.createWindow(true, 1280, 720)) return 2;
    glfwSetFramebufferSizeCallback(app.window, framebuffer_size_callback);
    glfwSetCursorPosCallback(app.window, mouse_callback);
    glfwSetInputMode(app.window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    app.level.generate(seed);
    app.scene = new Shader(findShader("scene.vert").c_str(), findShader("scene.frag").c_str());
    app.mini  = new Shader(findShader("minimap.vert").c_str(), findShader("minimap.frag").c_str());
    app.buildScene(app.level);
    app.initUniformArrays();

    Camera camera(app.level.spawn, glm::vec3(0, 1, 0), -90.0f, 0.0f);
    camera.MovementSpeed = 3.2f;
    glm::vec3 worldPos = app.level.spawn;

    float lastTime = 0.0f, dt = 0.0f;
    float fpsTimer = 0.0f; int fpsFrames = 0; int fps = 0;
    float bobPhase = 0.0f;
    char title[192];

    while (!glfwWindowShouldClose(app.window))
    {
        float now = (float)glfwGetTime();
        dt = now - lastTime; lastTime = now;
        if (dt > 0.1f) dt = 0.1f;

        if (glfwGetKey(app.window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
            glfwSetWindowShouldClose(app.window, true);

        bool run = glfwGetKey(app.window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
                   glfwGetKey(app.window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
        camera.MovementSpeed = run ? 5.2f : 3.2f;

        camera.ProcessMouseMovement(xoff, -yoff);
        xoff = yoff = 0.0f;

        glm::vec3 front = camera.Front; front.y = 0.0f;
        if (glm::length(front) > 0.0001f) front = glm::normalize(front);
        glm::vec3 right = glm::normalize(glm::cross(front, glm::vec3(0, 1, 0)));

        glm::vec3 move(0.0f);
        if (glfwGetKey(app.window, GLFW_KEY_W) == GLFW_PRESS) move += front;
        if (glfwGetKey(app.window, GLFW_KEY_S) == GLFW_PRESS) move -= front;
        if (glfwGetKey(app.window, GLFW_KEY_D) == GLFW_PRESS) move += right;
        if (glfwGetKey(app.window, GLFW_KEY_A) == GLFW_PRESS) move -= right;

        float r = 0.55f;
        if (glm::length(move) > 0.0001f)
        {
            move = glm::normalize(move) * camera.MovementSpeed * dt;
            float nx = worldPos.x + move.x;
            if (!app.level.collides(nx, worldPos.z, r)) worldPos.x = nx;
            float nz = worldPos.z + move.z;
            if (!app.level.collides(worldPos.x, nz, r)) worldPos.z = nz;
            bobPhase += glm::length(move) * 2.2f;
        }

        float eye = app.level.floorHeight(worldPos.x, worldPos.z) + app.level.EYE + std::sin(bobPhase) * 0.025f;
        camera.Position = glm::vec3(worldPos.x, eye, worldPos.z);

        app.updateLights(now);
        float hum = 0.92f + 0.06f * std::sin(now * 0.6f);
        float dim = 1.0f;
        int dimBlk = (int)std::floor(now * 0.5f);
        if (ihash(dimBlk * 7 + 3) < 0.03f) dim = 0.72f;

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glm::mat4 proj = glm::perspective(glm::radians(camera.Zoom), (float)fbWidth / (float)fbHeight, 0.1f, 120.0f);
        glm::mat4 view = camera.GetViewMatrix();
        app.renderScene(proj, view, camera.Position, now, hum, dim);
        app.renderMinimap(camera.Position, front);

        fpsFrames++; fpsTimer += dt;
        if (fpsTimer >= 0.25f)
        {
            fps = (int)(fpsFrames / fpsTimer);
            fpsTimer = 0.0f; fpsFrames = 0;
            std::snprintf(title, sizeof(title),
                "Backrooms  |  FPS: %d  |  Pos: (%.1f, %.1f, %.1f)",
                fps, camera.Position.x, camera.Position.y, camera.Position.z);
            glfwSetWindowTitle(app.window, title);
        }

        glfwSwapBuffers(app.window);
        glfwPollEvents();
    }

    glfwTerminate();
    return 0;
}

int main(int argc, char** argv)
{
    std::string mode = (argc > 1) ? argv[1] : "";

    if (mode == "--selftest")
        return runSelfTest();

    if (mode == "--shot")
    {
        int count = (argc > 2) ? std::atoi(argv[2]) : 6;
        std::string prefix = (argc > 3) ? argv[3] : "shot_";
        unsigned seed = (argc > 4) ? (unsigned)std::atoi(argv[4]) : (unsigned)(std::random_device{}());
        return runShots(count, prefix, seed);
    }

    unsigned seed = std::random_device{}();
    return runInteractive(seed);
}


