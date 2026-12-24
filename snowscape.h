#pragma once

#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <numbers>
#include <vector>
#include <cmath>

struct WinterMotion {
    QImage scenery;
    quint32 scenerySeed = 0x5a17;
    double wait = 3 + QRandomGenerator::global()->generateDouble() * 7;
    double progress = 0, altitude = 0, speed = 0;
    bool distant = false, reverse = false;
    struct Flake {
        double x, y, fall, depth, drift, phase, sway;
    };
    std::vector<Flake> flakes;
    double elapsed = 0, windX = 0;
    // Seconds relative to release. Only the wind-up follows the music;
    // once airborne the ball follows a continuous trajectory.
    double turn = -.6, flightTime = 1.1, arc = 37;
    int thrower = QRandomGenerator::global()->bounded(2) ? 1 : -1;
    int lobsLeft = 2 + QRandomGenerator::global()->bounded(3);
    int hitY = 145;
    bool fast = false;

    void seedSnow() {
        if (!flakes.empty())
            return;
        auto *rng = QRandomGenerator::global();
        flakes.reserve(220);
        while (flakes.size() < 220) {
            const double depth = rng->bounded(3);
            flakes.push_back({rng->generateDouble(), rng->generateDouble(),
                              rng->generateDouble() * 11. + 4. + depth * 3., depth,
                              (rng->generateDouble() - .5) * 2.4,
                              rng->generateDouble() * 6.28,
                              1.2 + rng->generateDouble() * 3.7});
        }
    }
    void advance(double dt, double pulse, double mids, double energy, double treble) {
        elapsed += dt;
        seedSnow();
        // Bass pushes the snow across the clearing; treble pulls it back.
        // Slow changes in level remain visible even during quiet passages.
        const double gust = qBound(-1., 1.,
            pulse * 1.15 - treble * .85 + .28 * std::sin(elapsed * .29));
        windX += (15. * gust - windX) * (1. - std::exp(-dt / .38));
        for (auto &f : flakes) {
            f.x += dt * (windX * (.42 + .28 * f.depth) + f.drift) / 320.;
            f.y += dt * (f.fall + 10 * energy + 4 * pulse) / 180.;
            f.x -= std::floor(f.x);
            f.y -= std::floor(f.y);
        }
        turn += dt * (turn < 0 ? 1 + qMin(.7, mids * 4) : 1);
        if (turn >= flightTime + (fast ? 2.85 : .25)) {
            auto *rng = QRandomGenerator::global();
            thrower = -thrower;
            // An odd number of turns between fast shots guarantees that
            // the child who just fell gets to deliver the next one.
            if (fast)
                lobsLeft = 5 + 2 * rng->bounded(3);
            fast = --lobsLeft == 0;
            if (fast)
                hitY = 141 + rng->bounded(10);
            turn = -.38 - rng->generateDouble() * 1.45;
            arc = fast ? 3. : 17 + rng->bounded(38);
            flightTime = fast ? .24 : .54 + arc * .015 + rng->generateDouble() * .28;
        }
        if (wait > 0) {
            wait -= dt;
            if (wait > 0)
                return;
            auto *rng = QRandomGenerator::global();
            distant = rng->bounded(2) == 0;
            reverse = rng->bounded(2) == 0;
            altitude = distant ? 34 : 24 + rng->bounded(16);
            speed = 1. / ((distant ? 16 : 11) + rng->bounded(5));
            progress = 0;
        }
        progress += dt * speed * (1 + energy * .35);
        if (progress >= 1)
            wait = 22 + QRandomGenerator::global()->bounded(29);
    }
};

inline QImage winterBackdrop(QSize size, quint32 seed) {
    QImage image(size, QImage::Format_RGB32);
    QPainter p(&image);
    const double scale = size.height() / 360.;
    const int w = int(std::ceil(size.width() / scale));
    p.scale(scale, scale);
    p.setPen(Qt::NoPen);
    QRandomGenerator random(seed);
    auto rect = [&](int x, int y, int width, int height, QRgb rgb) {
        p.fillRect(x, y, width, height, QColor::fromRgb(rgb));
    };
    auto ellipse = [&](int x, int y, int rx, int ry, QRgb rgb) {
        p.setBrush(QColor::fromRgb(rgb));
        p.drawEllipse(QPoint(x, y), rx, ry);
    };
    auto poly = [&](QPolygon points, QRgb rgb) {
        p.setBrush(QColor::fromRgb(rgb));
        p.drawPolygon(points);
    };
    // Stepped copper sky, with the brightest band just behind the peaks.
    for (int y = 0; y < 220; ++y) {
        const int i = qMin(16, y / 9);
        rect(0, y, w, 1, qRgb(17 + 8 * i, 17 + 5 * i, 51 + 9 * i));
    }
    for (int i = 0; i < w / 3; ++i) {
        const int x = random.bounded(w), y = random.bounded(130);
        rect(x, y, 1, 1, i % 3 ? 0x8899cc : 0xffffdd);
        if (i % 19 == 0) {
            rect(x - 2, y, 5, 1, 0x8899cc);
            rect(x, y - 3, 1, 7, 0x8899cc);
            rect(x, y, 1, 1, 0xffffff);
        }
    }
    const int moon = w * 3 / 4;
    for (int r = 66; r >= 32; r -= 3) {
        p.setBrush(QColor(170, 221, 255, 7 + (66 - r)));
        p.drawEllipse(QPoint(moon, 66), r, r);
    }
    ellipse(moon, 66, 31, 31, 0xffeebb);
    ellipse(moon - 2, 64, 29, 29, 0xffffdd);
    for (int i = 0; i < 16; ++i) {
        const int x = random.bounded(40) - 20, y = random.bounded(38) - 19;
        ellipse(moon + x, 66 + y, random.bounded(5) + 1, 2, 0xffeebb);
    }
    for (int layer = 0; layer < 2; ++layer) {
        for (int x = -50; x < w + 110; x += 65 + random.bounded(63)) {
            const int y = 98 + random.bounded(42) + 39 * layer;
            const QRgb dark = layer ? 0x223366 : 0x445599;
            QPainterPath mountain;
            mountain.moveTo(x-134, y+107);
            mountain.lineTo(x, y);
            mountain.lineTo(x+126, y+107);
            mountain.closeSubpath();
            p.fillPath(mountain, QColor::fromRgb(dark));
            // Random ridge highlights can extend past the slope near the summit.
            p.save();
            p.setClipPath(mountain, Qt::IntersectClip);
            poly({{x-134,y+107},{x,y},{x-8,y+28},{x-39,y+55},{x-47,y+80}},
                 layer ? 0x445588 : 0x7788bb);
            for (int i = 0; i < 13; ++i) {
                const int dx = random.bounded(75) - 39;
                const int h = 16 + random.bounded(34);
                poly({{x,y},{x+dx,y+h},{x+dx-9,y+h-12}},
                     dx < 0 ? 0x99aadd : 0x6677aa);
            }
            poly({{x-38,y+31},{x,y},{x+30,y+26},{x+7,y+14},{x+10,y+23},
                  {x-5,y+11},{x-19,y+32},{x-16,y+20}}, layer ? 0x8899cc : 0xddeeff);
            p.restore();
        }
    }
    for (int x = 0; x < w; x += 6) {
        const int y = 166 + int(9 * std::sin(x * .042)) - random.bounded(24);
        const auto shade = random.bounded(2) ? 0x113344 : 0x225555;
        for (int j = 0; j < 5; ++j) {
            poly({{x-4-j,y+16+7*j},{x,y+6*j},{x+4+j,y+16+7*j}},shade);
            poly({{x-4-j,y+16+7*j},{x,y+6*j},{x-1,y+12+7*j}},0x447777);
        }
        rect(x-4,y+38,9,36,shade);
    }
    rect(0, 208, w, 152, 0x8899cc);
    // Chalets with overhanging roofs, timber courses and amber light pools.
    for (int x = 0; x < w + 40; x += 71 + random.bounded(53)) {
        const int y = 209 + random.bounded(20), h = 25 + random.bounded(12);
        const int roof = y - h;
        ellipse(x, y, 48, 6, 0x6677aa);
        rect(x-23, roof, 60, h, 0x442244);
        rect(x-23, roof, 38, h, random.bounded(2) ? 0x773344 : 0x664455);
        for (int j = 2; j < h; j += 4)
            rect(x-22,roof+j,36,1,0x552233);
        rect(x+15,roof-23,8,21,0x332244);
        rect(x+13,roof-25,12,4,0xaabbdd);
        poly({{x-6,roof-27},{x+22,roof-27},{x+43,roof+4},{x+10,roof+4}},0x445588);
        poly({{x-6,roof-27},{x+22,roof-27},{x+40,roof},{x+12,roof}},0x99bbdd);
        poly({{x-27,roof+3},{x-6,roof-26},{x+16,roof+3}},0x552233);
        for (int i = -24; i <= 24; ++i) {
            const int edge = roof - 28 + std::abs(i) * 5 / 4;
            rect(x-6+i, edge, 1, 7 + random.bounded(4), 0x222244);
            rect(x-6+i, edge, 1, 4 + random.bounded(3), 0xddeeff);
        }
        if (random.bounded(2))
            ellipse(x-6,roof-6,4,4,0xffbb55);
        else {
            rect(x-10,roof-10,8,9,0x331122);
            rect(x-9,roof-9,6,7,0xffcc66);
            rect(x-7,roof-10,1,9,0x552233);
        }
        rect(x-10,y-21,10,21,0x331122);
        rect(x-8,y-18,6,9,0xffaa44);
        for (int dx : {-20, 3, 22}) {
            rect(x+dx-1,y-20,10,14,0x221133);
            p.setBrush(QColor(255,136,51,42));
            for (int r : {11,8,6})
                p.drawEllipse(QPoint(x+dx+4,y-13),r,r);
            rect(x+dx,y-19,8,11,0xffaa44);
            rect(x+dx,y-14,8,6,0xffee99);
            rect(x+dx+3,y-19,1,11,0x773344);
            rect(x+dx,y-15,8,1,0x773344);
            rect(x+dx-1,y-7,10,2,0xbbccff);
        }
        for (int r = 28; r > 3; r -= 3) {
            p.setBrush(QColor(255,187,102,34));
            p.drawEllipse(QPoint(x-5,y+1),r,r/4);
        }
    }
    for (int x = 0; x < w; ++x) {
        const int bank = 226 + int(7 * std::sin(x * .034) + 5 * std::sin(x * .067));
        rect(x, bank, 1, 360-bank, 0xbbddff);
        rect(x, bank, 1, 5, 0xeefaff);
        rect(x, bank+5, 1, 11, 0x99bbee);
        rect(x, bank+16, 1, 9, 0xaaccee);
        const int contour = 276 + int(12*std::cos(x*.024) + 4*std::sin(x*.049));
        for (int j=0; j<12; ++j) {
            const int v = 7 - std::abs(j-5) + random.bounded(2);
            rect(x,contour+j*3,1,3,qRgb(187-5*v,221-4*v,255-2*v));
        }
        const int near = 318 + int(10 * std::cos(x * .021));
        rect(x, near, 1, 360-near, 0xddeeff);
        rect(x, near, 1, 3, 0xffffff);
    }
    for (int i = 0; i < w; ++i)
        rect(random.bounded(w), 238 + random.bounded(122), 1 + random.bounded(5), 1,
             i % 3 ? 0xeefaff : 0x99bbee);
    for (int i = 0; i < w/2; ++i) {
        const int x = random.bounded(w), y = 321 + random.bounded(39);
        const int len = random.bounded(11) + 1;
        rect(x,y,len,1,0xbbddee);
        rect(x+1,y-1,len/2+1,1,0xeeffff);
    }
    auto fir = [&](int x, int y, int height) {
        ellipse(x,y,height/3,6,0x7799cc);
        const int crown = y-height;
        rect(x-3,y-17,6,17,0x442233);
        poly({{x,crown},{x-height/4,y-10},{x+height/4,y-10}},0x113322);
        // Solid overlapping skirts, with snow on the tips of the boughs.
        const int tiers = qMax(4,height/14);
        for (int i = tiers; i >= 1; --i) {
            const int base = crown + (height-11)*i/tiers;
            const int length = 2 + i*height/(3*tiers);
            for (int d : {-1,1}) {
                const int reach = length + random.bounded(4);
                for (int j = 0; j <= reach; ++j) {
                    const double f = double(j)/reach;
                    const int xx = x + d*j;
                    const int edge = base + int(4*std::sin(f*2.7)) - (j%7)/3;
                    const int depth = 1 + int(qMin(base-crown,19)*(1-f*f)) + random.bounded(2);
                    const int top = edge-depth;
                    rect(xx,top,1,depth,0x092b28);
                    rect(xx,top,1,depth*3/4,d<0 ? 0x185642 : 0x104436);
                    rect(xx,top,1,depth/2,d<0 ? 0x328059 : 0x206650);
                    if ((j+3*i)%9 < 6)
                        rect(xx,top,1,depth/4,0x55a578);
                    if ((j+5*i)%17 < 12 && f>.24) {
                        rect(xx,top,1,3,d<0 ? 0x99ccee : 0x7799bb);
                        rect(xx,top,1,1+int(f<.65),0xddeeff);
                    }
                }
            }
        }
        ellipse(x,y,10,2,0xddeeff);
    };
    fir(w/2,246,130);
    for (int x = 12; x < w/2 - 230; x += 90) {
        fir(x,267,150 + random.bounded(50));
        fir(w-x,275,145 + random.bounded(55));
    }
    // Young firs rooted in the foreground banks.
    for (int d : {-1,1}) {
        const int edge = d < 0 ? 0 : w;
        fir(edge-d*10,358,67);
        fir(edge-d*43,362,43);
        ellipse(edge-d*14,362,52,10,0x99bbdd);
        ellipse(edge-d*12,366,56,12,0xeeffff);
    }
    // Forked evergreen sprays extending inward from above the clearing.
    for (int side : {-1,1}) {
        p.save();
        if (side > 0) {
            p.translate(w,0);
            p.scale(-1,1);
        }
        const int extent = qMin(125,w/5);
        for (int i = 0; i < 3; ++i) {
            const int len = extent * (10-3*i)/10;
            for (int x = 0; x < len; ++x) {
                const int y = 16*i-9 + int(9*std::sin(2.8*x/len));
                rect(x,y,1,2+(len-x)/18,0x111b22);
                if (x%6)
                    continue;
                for (int d : {-1,1}) {
                    const int reach = 9+random.bounded(10);
                    for (int j = 0; j < reach; ++j) {
                        const int xx = x+j;
                        const int yy = y+d*(j-j*j/(2*reach));
                        const int n = 1+(reach-j)/4+random.bounded(2);
                        rect(xx,yy-n,1,2*n,0x0b3028);
                        rect(xx,yy-n,1,n,0x18553b);
                        if (j%2)
                            rect(xx,yy-n,1,2,0x448862);
                    }
                }
            }
        }
        p.restore();
    }
    p.end();
    return image;
}

// Reindeer gallop keyframes (11 poses). Each row stores, in order, the
// upper/lower angles of FrontA, FrontB, HindC and HindD in degrees:
// 0 = straight down, positive = toward the head, negative = toward the tail.
inline constexpr double ReindeerGait[11][8] = {
    {-10, -110,  75,   0, -10,  70,  25,  40},
    { 30,  -80,  55,  30,   5,  65,   5,  20},
    { 70,    0,  70,  60,  35,  40, -25, -10},
    { 80,   50,  55,  45,   5,  10, -50, -50},
    { 80,   75,  20,  15, -45, -35, -60, -65},
    { 65,   65, -10, -15, -55, -50, -55, -45},
    { 45,   40, -40, -45, -65, -60, -30,  10},
    {  5,    0, -30, -90, -80, -15, -60,   0},
    {-20,  -30,   0,-100, -45,  15, -30,  30},
    {-30,  -40,  10, -90, -25,  50, -10,  60},
    {-40,  -60,  35, -80, -10,  55,  10,  65},
};

// Draw in virtual 180-line coordinates. Keep the centre action in the safe
// area while extending the village and mountains across ultrawide screens.
inline void drawSnowscape(QImage &image, double t, double pulse, double treble,
                          WinterMotion &motion) {
    if (motion.scenery.size() != image.size())
        motion.scenery = winterBackdrop(image.size(), motion.scenerySeed);
    QPainter p(&image);
    p.drawImage(0, 0, motion.scenery);
    const double scale = image.height() / 180.;
    const int width = int(std::ceil(image.width() / scale));
    p.scale(scale, scale);
    p.setPen(Qt::NoPen);
    const QColor snow(238, 255, 255), ice(153, 204, 255), ink(17, 17, 51);
    const QColor red(221, 34, 51), gold(255, 204, 68);
    bool silhouette = false;
    auto colour = [&](QColor c) { return silhouette ? QColor(0, 0, 17) : c; };
    auto box = [&](int x, int y, int w, int h, QColor c) { p.fillRect(x, y, w, h, colour(c)); };
    auto oval = [&](int x, int y, int w, int h, QColor c) {
        p.setBrush(colour(c));
        p.drawEllipse(QRect(x - w, y - h, 2 * w, 2 * h));
    };
    auto tri = [&](int x, int y, int w, int h, QColor c) {
        p.setBrush(colour(c));
        const QPoint points[]{{x, y}, {x + w, y + h}, {x - w, y + h}};
        p.drawPolygon(points, 3);
    };
    auto line = [&](int x, int y, int ex, int ey, QColor c) {
        p.setPen(colour(c));
        p.drawLine(x, y, ex, ey);
        p.setPen(Qt::NoPen);
    };
    // Offset highlight and crescent shadow, drawn in half-steps so the
    // sprite contours use all 360 scanlines of a widescreen frame.
    auto round = [&](int x, int y, int rx, int ry, QColor dark, QColor base, QColor light) {
        oval(x, y, rx, ry, dark);
        if (silhouette)
            return;
        p.setBrush(base);
        p.drawEllipse(QRectF(x-rx+.5, y-ry+.5, rx*1.76, ry*1.69));
        p.setBrush(light);
        p.drawEllipse(QRectF(x-rx+1, y-ry+1, rx*1.34, ry*1.19));
    };
    p.setBrush(QColor(255, 238, 170, int(pulse * 65)));
    p.drawEllipse(QPoint(width * 3 / 4, 33), 17, 17);
    for (int tier = 0; tier < 6; ++tier) {
        const int radius = 3 + tier * 3;
        for (int j = -radius; j <= radius; j += 5) {
            const int x = width / 2 + j, y = 71 + tier * 9 + int(2 * std::cos(j * .31));
            const QColor bulb = (tier + j + int(t * 2)) % 3 == 0 ? red : gold;
            oval(x, y, 2, 2, QColor(bulb.red(), bulb.green(), 55, 80 + int(90 * pulse)));
            box(x, y, 1, 1, pulse > .65 ? snow : bulb);
        }
    }
    const int top = width / 2;
    line(top, 51, top, 63, gold);
    line(top - 5, 57, top + 5, 57, gold);
    oval(top, 57, 2, 2, snow);
    auto sleigh = [&] {
        line(0, 8, 27, 8, gold);
        line(27, 8, 31, 4, gold);
        box(6, 5, 2, 3, gold);
        box(21, 5, 2, 3, gold);
        round(8,-4,7,7,QColor(85,34,17),QColor(153,68,34),QColor(204,119,51));
        round(17,-3,6,7,QColor(102,17,34),red,QColor(255,85,51));
        round(17,-8,5,6,ice,QColor(204,221,238),snow);
        box(17, -11, 5, 4, QColor(255, 187, 136));
        box(20,-10,1,1,ink);
        box(21,-9,2,2,QColor(238,119,85));
        tri(16, -18, 6, 7, red);
        line(12,-16,16,-17,red);
        box(11,-13,11,2,snow);
        oval(11, -16, 2, 2, snow);
        round(23,-3,3,2,ink,QColor(51,85,68),QColor(85,153,102));
        box(4, 0, 21, 6, QColor(119,17,34));
        box(4, 0, 20, 4, red);
        box(0, -5, 5, 9, red);
        line(0,-5,5,0,gold);
        line(5,0,24,0,gold);
        line(24,0,27,-4,gold);
        for (int x = 7; x < 23; x += 5)
            box(x,2,2,1,gold);
        line(21, 0, 71, -6, gold);
        for (int i = 0; i < 2; ++i) {
            const double pose = std::fmod(t / 0.08 + i * 4.4, 11.0);
            const int x = 42 + i * 22;
            // Body is highest in the first poses, then settles for the push.
            const double bob = -3.0 * qMax(0.0, std::cos(2 * std::numbers::pi * pose / 11.0));
            const int y = -3 + int(bob);
            const QColor fur(170, 85, 34), far(102, 51, 34);
            round(x,y,7,3,QColor(85,34,34),fur,QColor(221,136,68));
            box(x + 4, y - 7, 4, 7, fur);
            box(x + 5, y - 8, 7, 4, fur);
            box(x+8,y-7,1,1,ink);
            box(x+4,y-3,4,1,red);
            line(x-6,y,x-9,y-3,snow);
            oval(x + 12, y - 6, 2, 2, red);
            line(x + 5, y - 8, x + 1, y - 13, gold);
            line(x + 5, y - 8, x + 6, y - 14, gold);
            // Catmull-Rom interpolation around the 11-pose loop.
            auto sample = [&](int leg, double pos) {
                const int k = int(pos) % 11;
                const double f = pos - int(pos);
                const int p0 = (k + 10) % 11, p1 = k, p2 = (k + 1) % 11,
                          p3 = (k + 2) % 11;
                auto cat = [&](int idx) {
                    const double a = ReindeerGait[p0][idx], b = ReindeerGait[p1][idx],
                                 c = ReindeerGait[p2][idx], d = ReindeerGait[p3][idx];
                    return 0.5 * ((2 * b) + (-a + c) * f + (2 * a - 5 * b + 4 * c - d) * f * f +
                                  (-a + 3 * b - 3 * c + d) * f * f * f);
                };
                return std::pair(cat(leg * 2), cat(leg * 2 + 1));
            };
            auto drawLeg = [&](int ax, int ay, double u, double l, QColor c) {
                const double ru = u * std::numbers::pi / 180.;
                const double rl = l * std::numbers::pi / 180.;
                const int kneeX = ax + int(std::lround(4 * std::sin(ru)));
                const int kneeY = ay + int(std::lround(4 * std::cos(ru)));
                const int hoofX = kneeX + int(std::lround(4 * std::sin(rl)));
                const int hoofY = kneeY + int(std::lround(4 * std::cos(rl)));
                line(ax, ay, kneeX, kneeY, c);
                line(kneeX, kneeY, hoofX, hoofY, c);
                box(hoofX - 1, hoofY, 2, 1, ink);
            };
            // Far legs (darker, drawn first) sit a touch higher and inward.
            auto fa = sample(0, pose), fb = sample(1, pose);
            auto hc = sample(2, pose), hd = sample(3, pose);
            drawLeg(x - 3, y, hc.first, hc.second, far);
            drawLeg(x + 5, y, fa.first, fa.second, far);
            drawLeg(x - 4, y + 1, hd.first, hd.second, fur);
            drawLeg(x + 4, y + 1, fb.first, fb.second, fur);
        }
    };
    if (motion.wait <= 0) {
        p.save();
        silhouette = motion.distant;
        const double size = silhouette ? .44 : 1.;
        const double x = motion.progress * (width + 80 * size) - 80 * size;
        p.translate(motion.reverse ? width - x : x,
                    motion.altitude + (silhouette ? 2 : 5) * std::sin(t * 1.3));
        p.scale(motion.reverse ? -size : size, size);
        sleigh();
        silhouette = false;
        p.restore();
    }
    const int centre = width / 2, span = qMin(53, width / 5);
    const double impact = motion.turn - motion.flightTime;
    const int side = motion.thrower;
    auto smooth = [](double f) {
        f = qBound(0., f, 1.);
        return f * f * (3 - 2 * f);
    };
    const double topple = motion.fast ? smooth(impact / .34) - smooth((impact - 1.88) / .77) : 0.;
    const bool laughing = motion.fast && impact > .38 && impact < 1.92;
    auto snowman = [&](int d) {
        const int m = centre + d * qMin(width / 2 - 18, 97);
        const QColor blue(85,119,187), frost(187,221,255);
        round(m,136,15,13,blue,frost,snow);
        round(m,123,12,11,blue,frost,snow);
        round(m,107,10,10,blue,frost,snow);
        oval(m,99,13,3,ink);
        box(m - 7, 88, 14, 11, ink);
        box(m - 5, 89, 3, 8, QColor(68,68,102));
        box(m-7,95,14,3,red);
        oval(m,88,7,2,QColor(68,85,119));
        oval(m-1,87,4,1,snow);
        oval(m,115,10,3,QColor(136,17,51));
        box(m-8,113,16,3,red);
        box(m+5,115,4,11,red);
        for(int j=0;j<3;++j)
            box(m+5,117+3*j,4,1,gold);
        for (int k : {-1, 1}) {
            box(m + 4 * k, 103, 2, 2, ink);
            line(m + 10 * k, 124, m + 20 * k, 115, ink);
            line(m + 16 * k, 118, m + 16 * k, 114, ink);
            line(m + 17 * k, 117, m + 21 * k, 117, ink);
        }
        for (int j=0;j<11;++j)
            box(m-d*j,106,1,1+(10-j)/4,j<3 ? QColor(221,85,0) : QColor(255,153,17));
        for (int j=-4;j<=4;j+=2)
            box(m+j,111-j*j/8,1,1,ink);
        for (int k : {121, 127, 137})
            round(m,k,2,2,ink,ink,QColor(68,85,119));
    };
    // Ground shadows sit beneath all figures. Draw the child shadows first,
    // then the background snowmen, then the children, so a falling child is
    // never covered by a snowman's shadow or body on either side.
    for (int d : {-1, 1}) {
        const int x = centre + d * span;
        const double lean = d != side ? topple : 0;
        oval(x+3+int(d*lean*15), 160, 15+int(lean*6), 2, ice);
    }
    if (width >= 166) {
        for (int d : {-1, 1}) {
            const int m = centre + d * qMin(width / 2 - 18, 97);
            oval(m+5, 147, 21, 3, QColor(119,153,204));
            snowman(d);
        }
    }
    for (int d : {-1, 1}) {
        const int x = centre + d * span;
        const bool laugh = laughing && d == side;
        const int bounce = laugh ? int(4 * std::abs(std::sin(impact * 12))) : 0;
        const int y = 146 - bounce + (d != side && !motion.fast && impact > -.15 ? 4 : 0);
        const QColor coat = d < 0 ? red : QColor(17, 102, 170);
        const QColor shadow = d < 0 ? QColor(102,17,51) : QColor(17,34,85);
        const QColor rim = d < 0 ? QColor(255,102,68) : QColor(68,170,221);
        const double lean = d != side ? topple : 0;
        p.save();
        p.translate(x, 159 - 6 * lean);
        p.rotate(d * (86 * lean + (laugh ? 7 + bounce : 0)));
        p.translate(-x, -159);
        for (int k : {-1, 1}) {
            const int leg = x + k*4;
            box(leg-3,y+3,5,157-y,ink);
            box(leg-2,y+5,2,154-y,QColor(68,85,136));
            box(leg-3,155,5,2,QColor(136,102,85));
            oval(leg-d,159,4,2,ink);
            line(leg-2,157,leg+1,157,QColor(119,85,68));
        }
        round(x,y,8,9,shadow,coat,rim);
        box(x-6,y+5,12,2,shadow);
        for (int j : {-3,0,3})
            box(x-d*4,y+j,1,1,gold);
        round(x,y-11,6,7,QColor(119,51,34),QColor(221,136,85),QColor(255,204,153));
        if (laugh) {
            line(x-4*d,y-12,x-2*d,y-13,ink);
            oval(x-2*d,y-9,2,1+bounce/2,ink);
        } else {
            box(x - 3 * d, y - 12, 1, 2, ink);
        }
        box(x - 6 * d, y - 10, 2, 2, QColor(255,170,102));
        box(x - 2 * d, y - 9, 2, 1, QColor(238,102,85));
        round(x+d, y-16, 7, 5,shadow,coat,rim);
        box(x-6,y-16,13,2,snow);
        for (int j=-5;j<6;j+=3)
            box(x+j,y-15,1,1,coat);
        round(x+3*d,y-21,3,3,ice,snow,snow);
        box(x-6,y-7,13,3,QColor(204,102,17));
        box(x-6,y-7,12,2,gold);
        for (int j=0;j<12;++j)
            box(x+d*(5+j), y-6+int(2*std::sin(t*3+j*.4)), 1, 3, j%4 ? gold : red);
        const int arm = laugh ? 3 + bounce : d == side
            ? int(9 * qMax(0., 1 - std::abs(motion.turn) / .32)) : int(lean * 7);
        line(x-4*d,y,x-9*d,y-arm,shadow);
        round(x-8*d,y-arm,3,3,ink,shadow,coat);
        round(x+4*d,y-1,4,5,shadow,coat,rim);
        round(x+3*d,y+3,3,3,ink,shadow,coat);
        p.restore();
        if (laugh) {
            for (int i = 0; i < 3; ++i)
                line(x-d*9, y-11-i*3, x-d*(12+bounce), y-10-i*5, gold);
        }
    }
    const double flight = qBound(0., motion.turn / motion.flightTime, 1.);
    if (motion.turn >= -.32 && impact < 0) {
        const int x = centre + int(side * (span - 8) * (1 - 2 * flight));
        const int y = 137 + (motion.fast ? int((motion.hitY - 137) * flight) : 0) +
                      int(qMax(0., -motion.turn) * 28) -
                      int(4 * motion.arc * flight * (1 - flight));
        if (motion.fast && flight > .12)
            for (int i : {-2,0,2})
                line(x+4*side,y+i,x+(i ? 12 : 18)*side,y+i,snow);
        oval(x, y, 4, 4, QColor(85, 136, 204));
        oval(x, y - 1, 3, 3, snow);
    } else if (motion.fast && impact >= 0 && impact < .78) {
        // Two little sprays: the snowball breaks up, then boots hit the drift.
        for (int i = 0; i < 30; ++i) {
            const bool landing = i >= 12;
            const double age = impact - (landing ? .32 : 0.);
            if (age < 0 || age > .45)
                continue;
            const int x = centre - side * (span + (landing ? 22 : -7)) +
                          int(age * ((i * 43) % 119 - 59));
            const int y = (landing ? 158 : motion.hitY) + int(age * (155 * age - 38 - i % 7 * 7));
            oval(x, y, 1 + (i % 3 == 0), 1, snow);
        }
    }
    motion.seedSnow();
    for (const auto &f : motion.flakes) {
        const int x = (int(f.x * width + f.sway * std::sin(motion.elapsed * 1.7 + f.phase)) % width + width) % width;
        const int y = int(f.y * 180);
        const bool glint = std::sin(motion.elapsed * 5.3 + f.phase) + treble * 2 > 1.25;
        if (f.depth == 2) {
            box(x, y, 2, 2, glint ? snow : QColor(204, 238, 255));
            if (!glint)
                box(x, y - 1, 1, 1, snow);
        } else
            box(x, y, 1, 1, glint ? snow : f.depth ? QColor(221, 238, 255) : ice);
    }
}
