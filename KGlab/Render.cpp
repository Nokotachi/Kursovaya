#include "Render.h"
#include "GUItextRectangle.h"

#include <windows.h>
#include <gdiplus.h>
#pragma comment (lib,"Gdiplus.lib")
    using namespace Gdiplus;

#include <GL/gl.h>
#include <GL/glu.h>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <vector>
#include <cmath>

#ifdef _DEBUG
#include <Debugapi.h>
struct debug_print
{
    template <class C> debug_print& operator<<(const C& a)
    {
        OutputDebugStringA((std::stringstream() << a).str().c_str());
        return *this;
    }
} debout;
#else
struct debug_print
{
    template <class C> debug_print& operator<<(const C& a)
    {
        return *this;
    }
} debout;
#endif

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include "MyOGL.h"
extern OpenGL gl;
#include "Light.h"
Light light;
#include "Camera.h"
Camera camera;

bool texturing = true;
bool lightning = true;
bool alpha = false;

struct Point3D { double x, y, z; };

GuiTextRectangle text;
GLuint texId;

void switchModes(OpenGL* sender, KeyEventArg arg)
{
    auto key = LOWORD(MapVirtualKeyA(arg.key, MAPVK_VK_TO_CHAR));
    switch (key)
    {
    case 'L': lightning = !lightning; break;
    case 'T': texturing = !texturing; break;
    case 'A': alpha = !alpha; break;
    }
}

// Контур фигуры 
std::vector<Point3D> getContour() {
    std::vector<Point3D> pts;

    Point3D V0 = { 1.5, 1.7, 0 };
    Point3D V1 = { 1.0, 1.1, 0 };
    Point3D V2 = { 0.2, 1.4, 0 };
    Point3D V3 = { 0.8, 0.9, 0 };
    Point3D V4 = { 0.7, 0.4, 0 };
    Point3D V5 = { 1.0, 0.9, 0 };
    Point3D V6 = { 1.4, 0.7, 0 };
    Point3D V7 = { 1.8, 1.0, 0 };

    pts.push_back(V0);
    pts.push_back(V1);
    pts.push_back(V2);
    pts.push_back(V3);
    pts.push_back(V4);
    pts.push_back(V5);
    pts.push_back(V6);

    Point3D midG = { (V6.x + V7.x) / 2, (V6.y + V7.y) / 2, 0 };
    double nxG = V7.y - V6.y;
    double nyG = -(V7.x - V6.x);
    Point3D pcG = { midG.x + nxG * 0.5, midG.y + nyG * 0.5, 0 };
    for (int i = 1; i < 10; ++i) {
        double t = i / 10.0;
        pts.push_back({ (1 - t) * (1 - t) * V6.x + 2 * (1 - t) * t * pcG.x + t * t * V7.x,
                        (1 - t) * (1 - t) * V6.y + 2 * (1 - t) * t * pcG.y + t * t * V7.y, 0 });
    }
    pts.push_back(V7);

    Point3D midP = { (V7.x + V0.x) / 2, (V7.y + V0.y) / 2, 0 };
    double nxP = V0.y - V7.y;
    double nyP = -(V0.x - V7.x);
    Point3D pcP = { midP.x - nxP * 0.3, midP.y - nyP * 0.3, 0 };
    for (int i = 1; i < 10; ++i) {
        double t = i / 10.0;
        pts.push_back({ (1 - t) * (1 - t) * V7.x + 2 * (1 - t) * t * pcP.x + t * t * V0.x,
                        (1 - t) * (1 - t) * V7.y + 2 * (1 - t) * t * pcP.y + t * t * V0.y, 0 });
    }

    return pts;
}

// Вспомогательная функция для сохранения PNG
int GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0, size = 0;
    GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    ImageCodecInfo* pImageCodecInfo = (ImageCodecInfo*)(malloc(size));
    if (pImageCodecInfo == NULL) return -1;
    GetImageEncoders(num, size, pImageCodecInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pImageCodecInfo[j].MimeType, format) == 0) {
            *pClsid = pImageCodecInfo[j].Clsid;
            free(pImageCodecInfo);
            return j;
        }
    }
    free(pImageCodecInfo);
    return -1;
}

// Генератор развертки
void GenerateUVMapImage() {
    GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken;
    GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

    {
        int width = 1024;
        int height = 1024;
        Bitmap bitmap(width, height, PixelFormat32bppARGB);
        Graphics g(&bitmap);
        g.SetSmoothingMode(SmoothingModeAntiAlias);

        SolidBrush bgBrush(Color(255, 255, 255, 255));
        g.FillRectangle(&bgBrush, 0, 0, width, height);

        Pen pen(Color(255, 0, 0, 0), 2);

        std::vector<Point3D> pts = getContour();
        double Z_BOT = 0.0, Z_TOP = 0.5;
        double S = 0.3, min_x = 0.2, min_y = 0.4;
        double u_offset_bot = 0.5;

        auto mapToPixel = [&](double u, double v, float& px, float& py) {
            px = (float)(u * width);
            py = (float)((1.0 - v) * height);
            };

        std::vector<PointF> topPts(pts.size());
        std::vector<PointF> botPts(pts.size());

        for (size_t i = 0; i < pts.size(); ++i) {
            float px, py;
            mapToPixel((pts[i].x - min_x) * S, (pts[i].y - min_y) * S, px, py);
            topPts[i] = PointF(px, py);
            mapToPixel((pts[i].x - min_x) * S + u_offset_bot, (pts[i].y - min_y) * S, px, py);
            botPts[i] = PointF(px, py);
        }
        g.DrawPolygon(&pen, topPts.data(), (INT)topPts.size());
        g.DrawPolygon(&pen, botPts.data(), (INT)botPts.size());

        std::vector<double> p_dist;
        double perimeter = 0;
        p_dist.push_back(0.0);
        for (size_t i = 0; i < pts.size(); ++i) {
            Point3D p1 = pts[i];
            Point3D p2 = pts[(i + 1) % pts.size()];
            perimeter += sqrt(pow(p2.x - p1.x, 2) + pow(p2.y - p1.y, 2));
            p_dist.push_back(perimeter);
        }

        size_t split_idx = pts.size() / 2;
        double p_split = p_dist[split_idx];
        for (size_t i = 0; i < pts.size(); ++i) {
            bool is_second = (i >= split_idx);
            double v_offset = is_second ? 0.7 : 0.5;
            double p_offset = is_second ? p_split : 0.0;

            double u1 = (p_dist[i] - p_offset) * S;
            double u2 = (p_dist[i + 1] - p_offset) * S;
            double v1 = v_offset;
            double v2 = v_offset + (Z_TOP - Z_BOT) * S;

            float px1, py1, px2, py2;
            mapToPixel(u1, v1, px1, py1);
            mapToPixel(u2, v2, px2, py2);

            g.DrawRectangle(&pen, px1, py2, px2 - px1, py1 - py2);
        }

        CLSID pngClsid;
        GetEncoderClsid(L"image/png", &pngClsid);
        bitmap.Save(L"uv_map_generated.png", &pngClsid, NULL);
    }
    GdiplusShutdown(gdiplusToken);
}


void initRender()
{
    GenerateUVMapImage(); // Генерируем развертку

    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenTextures(1, &texId);
    glBindTexture(GL_TEXTURE_2D, texId);

    int x, y, n;
    unsigned char* data = stbi_load("texture.png", &x, &y, &n, 4);

    if (data) {
        unsigned char* _tmp = new unsigned char[x * 4];
        for (int i = 0; i < y / 2; ++i)
        {
            std::memcpy(_tmp, data + i * x * 4, x * 4);
            std::memcpy(data + i * x * 4, data + (y - 1 - i) * x * 4, x * 4);
            std::memcpy(data + (y - 1 - i) * x * 4, _tmp, x * 4);
        }
        delete[] _tmp;

        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, x, y, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
        stbi_image_free(data);
    }

    glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);

    camera.caclulateCameraPos();
    gl.WheelEvent.reaction(&camera, &Camera::Zoom);
    gl.MouseMovieEvent.reaction(&camera, &Camera::MouseMovie);
    gl.MouseLeaveEvent.reaction(&camera, &Camera::MouseLeave);
    gl.MouseLdownEvent.reaction(&camera, &Camera::MouseStartDrag);
    gl.MouseLupEvent.reaction(&camera, &Camera::MouseStopDrag);

    gl.MouseMovieEvent.reaction(&light, &Light::MoveLight);
    gl.KeyDownEvent.reaction(&light, &Light::StartDrug);
    gl.KeyUpEvent.reaction(&light, &Light::StopDrug);

    gl.KeyDownEvent.reaction(switchModes);
    text.setSize(512, 180);

    camera.setPosition(2, 1.5, 1.5);
}

void Render(double delta_time)
{
    glEnable(GL_DEPTH_TEST);

    if (gl.isKeyPressed('F'))
    {
        light.SetPosition(camera.x(), camera.y(), camera.z());
    }
    camera.SetUpCamera();
    light.SetUpLight();

    gl.DrawAxes();

    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);

    if (lightning) glEnable(GL_LIGHTING);
    if (texturing)
    {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, texId);
    }

    // --- НАСТРОЙКА ИСТОЧНИКА СВЕТА ---
    float lamb[] = { 0.4f, 0.4f, 0.4f, 0.0f };
    float ldif[] = { 1.0f, 1.0f, 1.0f, 0.0f };
    float lspec[] = { 1.0f, 1.0f, 1.0f, 0.0f };

    float lposition[] = { (float)light.x(), (float)light.y(), (float)light.z(), 1.0f };

    glLightfv(GL_LIGHT0, GL_AMBIENT, lamb);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, ldif);
    glLightfv(GL_LIGHT0, GL_SPECULAR, lspec);
    glLightfv(GL_LIGHT0, GL_POSITION, lposition);

    glEnable(GL_LIGHT0); 

    //=============НАСТРОЙКА МАТЕРИАЛА==============
    float amb[] = { 0.5f, 0.5f, 0.5f, 1.0f };
    float dif[] = { 1.0f, 1.0f, 1.0f, 1.0f };
    float spec[] = { 0.9f, 0.8f, 0.3f, 1.0f };
    float sh = 0.2f * 256;

    glMaterialfv(GL_FRONT, GL_AMBIENT, amb);
    glMaterialfv(GL_FRONT, GL_DIFFUSE, dif);
    glMaterialfv(GL_FRONT, GL_SPECULAR, spec);
    glMaterialf(GL_FRONT, GL_SHININESS, sh);
    glShadeModel(GL_SMOOTH);

    //============ РИСОВАТЬ ТУТ ==============
    std::vector<Point3D> pts = getContour();
    double Z_BOT = 0.0;
    double Z_TOP = 0.5;
    Point3D center = { 1.0, 1.0, 0 };

    std::vector<double> p_dist;
    double perimeter = 0;
    p_dist.push_back(0.0);
    for (size_t i = 0; i < pts.size(); ++i) {
        Point3D p1 = pts[i];
        Point3D p2 = pts[(i + 1) % pts.size()];
        double dist = sqrt(pow(p2.x - p1.x, 2) + pow(p2.y - p1.y, 2));
        perimeter += dist;
        p_dist.push_back(perimeter);
    }

    double S = 0.3;
    double min_x = 0.2;
    double min_y = 0.4;

    glDisable(GL_BLEND);
    if (texturing) glColor3d(1, 1, 1);
    else glColor3d(0.5, 0.5, 0.5);

    // --- ДНО ---
    glBegin(GL_TRIANGLE_FAN);
    glNormal3d(0, 0, -1);
    double u_offset_bot = 0.5;
    glTexCoord2d((center.x - min_x) * S + u_offset_bot, (center.y - min_y) * S);
    glVertex3d(center.x, center.y, Z_BOT);

    for (int i = (int)pts.size() - 1; i >= 0; --i) {
        glTexCoord2d((pts[i].x - min_x) * S + u_offset_bot, (pts[i].y - min_y) * S);
        glVertex3d(pts[i].x, pts[i].y, Z_BOT);
    }
    glTexCoord2d((pts.back().x - min_x) * S + u_offset_bot, (pts.back().y - min_y) * S);
    glVertex3d(pts.back().x, pts.back().y, Z_BOT);
    glEnd();

    // --- БОКОВЫЕ ГРАНИ ---
    glBegin(GL_QUADS);
    size_t split_idx = pts.size() / 2;
    double p_split = p_dist[split_idx];

    for (size_t i = 0; i < pts.size(); ++i) {
        Point3D p1 = pts[i];
        Point3D p2 = pts[(i + 1) % pts.size()];

        double dx = p2.x - p1.x;
        double dy = p2.y - p1.y;
        double len = sqrt(dx * dx + dy * dy);

        double nx = dy / len;
        double ny = -dx / len;

        glNormal3d(nx, ny, 0);

        if (!texturing) glColor3d(0.3 + 0.5 * (i % 3) / 2.0, 0.6, 0.3 + 0.5 * (i % 2));
        else glColor3d(1, 1, 1);

        bool is_second = (i >= split_idx);
        double v_offset = is_second ? 0.7 : 0.5;
        double p_offset = is_second ? p_split : 0.0;

        double u1 = (p_dist[i] - p_offset) * S;
        double u2 = (p_dist[i + 1] - p_offset) * S;
        double v1 = v_offset;
        double v2 = v_offset + (Z_TOP - Z_BOT) * S;

        glTexCoord2d(u1, v1); glVertex3d(p1.x, p1.y, Z_BOT);
        glTexCoord2d(u2, v1); glVertex3d(p2.x, p2.y, Z_BOT);
        glTexCoord2d(u2, v2); glVertex3d(p2.x, p2.y, Z_TOP);
        glTexCoord2d(u1, v2); glVertex3d(p1.x, p1.y, Z_TOP);
    }
    glEnd();

    // --- КРЫШКА ---
    if (alpha) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glColor4d(1, 1, 1, 0.6);
    }
    else {
        glDisable(GL_BLEND);
        glColor4d(1, 1, 1, 1.0);
    }

    if (!texturing) glColor4d(0.8, 0.2, 0.8, alpha ? 0.6 : 1.0);

    glBegin(GL_TRIANGLE_FAN);
    glNormal3d(0, 0, 1);

    glTexCoord2d((center.x - min_x) * S, (center.y - min_y) * S);
    glVertex3d(center.x, center.y, Z_TOP);

    for (size_t i = 0; i < pts.size(); ++i) {
        glTexCoord2d((pts[i].x - min_x) * S, (pts[i].y - min_y) * S);
        glVertex3d(pts[i].x, pts[i].y, Z_TOP);
    }
    glTexCoord2d((pts[0].x - min_x) * S, (pts[0].y - min_y) * S);
    glVertex3d(pts[0].x, pts[0].y, Z_TOP);
    glEnd();

    light.DrawLightGizmo();

    //================Сообщение в верхнем левом углу=======================
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, gl.getWidth() - 1, 0, gl.getHeight() - 1, 0, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    std::wstringstream ss;
    ss << std::fixed << std::setprecision(3) << "T - " << (texturing ? L"[вкл]выкл" : L"вкл[выкл]") << L" текстур\n"
        << "L - " << (lightning ? L"[вкл]выкл" : L"вкл[выкл]") << L" освещение\n"
        << "A - " << (alpha ? L"[вкл]выкл" : L"вкл[выкл]") << L" альфа-наложение\n"
        << L"F - переместить свет в позицию камеры\n"
        << L"G - двигать свет по горизонтали\n"
        << L"G+ЛКМ - двигать свет по вертикали\n"
        << L"Координаты света: (" << std::setw(7) << light.x() << "," << std::setw(7) << light.y() << "," << std::setw(7) << light.z() << ")\n"
        << L"Координаты камеры: (" << std::setw(7) << camera.x() << "," << std::setw(7) << camera.y() << "," << std::setw(7) << camera.z() << ")\n"
        << L"Параметры камеры: R=" << std::setw(7) << camera.distance() << ", fi1=" << std::setw(7) << camera.fi1() << ", fi2=" << std::setw(7) << camera.fi2() << '\n'
        << L"delta_time: " << std::setprecision(5) << delta_time << std::endl;

    text.setPosition(10, gl.getHeight() - 10 - 180);
    text.setText(ss.str().c_str());
    text.Draw();

    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
}