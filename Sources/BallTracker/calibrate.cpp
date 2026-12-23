#include "calibrate.h"
#include "common.hpp"
#include <opencv2/calib.hpp>
#include <opencv2/core.hpp>
#include <opencv2/geometry.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/objdetect.hpp>
#include <opencv2/objdetect/aruco_detector.hpp>
#include <opencv2/objdetect/charuco_detector.hpp>

using namespace hl;

namespace {

constexpr int kTeeMarker = 40, kFrontMarker = 41;

cv::aruco::Dictionary dictionary() { return cv::aruco::getPredefinedDictionary(cv::aruco::DICT_4X4_50); }

cv::aruco::CharucoBoard lens_board() {
    return cv::aruco::CharucoBoard(cv::Size(HL_BOARD_COLS, HL_BOARD_ROWS), HL_BOARD_SQUARE,
                                   HL_BOARD_SQUARE * 0.74, dictionary());
}

cv::Mat matrix(const HLCamera &c) {
    return cv::Mat(cv::Matx33d(c.fx, 0, c.cx, 0, c.fy, c.cy, 0, 0, 1));
}
cv::Mat distortion(const HLCamera &c) {
    return cv::Mat(cv::Matx<double, 1, 5>(c.k1, c.k2, c.p1, c.p2, c.k3));
}

/// Marker corners on the ground, clockwise from the printed top left.
/// The top of the page points to centre field (+x), so page-left is +y.
void ground_corners(double x, std::vector<cv::Point3f> &out) {
    float h = HL_MARKER_SIZE / 2, c = (float)x;
    out.insert(out.end(), {{c + h, h, 0}, {c + h, -h, 0}, {c - h, -h, 0}, {c - h, h, 0}});
}

} // namespace

struct HLLens {
    cv::Size size;
    std::vector<std::vector<cv::Point3f>> object;
    std::vector<std::vector<cv::Point2f>> image;
};

extern "C" void hl_print_pixels(HLPrint kind, uint8_t *out, int width, int height) {
    cv::Mat target(height, width, CV_8U, out), img;
    if (kind == HL_PRINT_LENS_BOARD)
        lens_board().generateImage(cv::Size(width, height), img, 0, 1);
    else
        cv::aruco::generateImageMarker(dictionary(), kind == HL_PRINT_TEE_MARKER ? kTeeMarker : kFrontMarker,
                                       width, img, 1);
    cv::resize(img, target, cv::Size(width, height), 0, 0, cv::INTER_NEAREST);
}

extern "C" HLLens *hl_lens_create(int width, int height) { return new HLLens{cv::Size(width, height), {}, {}}; }
extern "C" void hl_lens_destroy(HLLens *l) { delete l; }
extern "C" int hl_lens_views(const HLLens *l) { return (int)l->image.size(); }

extern "C" int hl_lens_add(HLLens *l, const uint8_t *gray, int stride) try {
    cv::Mat img(l->size, CV_8U, const_cast<uint8_t *>(gray), stride);
    cv::aruco::CharucoBoard board = lens_board();
    cv::aruco::CharucoDetector detector(board);
    std::vector<cv::Point2f> corners;
    std::vector<int> ids;
    detector.detectBoard(img, corners, ids);
    if (ids.size() < 10) return 0;
    std::vector<cv::Point3f> obj;
    std::vector<cv::Point2f> pts;
    board.matchImagePoints(corners, ids, obj, pts);
    if (obj.size() < 10) return 0;
    l->object.push_back(obj);
    l->image.push_back(pts);
    return (int)ids.size();
} catch (const cv::Exception &) { return 0; }

extern "C" double hl_lens_solve(HLLens *l, HLCamera *c) try {
    if (l->image.size() < 8) return -1;
    cv::Mat K, D;
    std::vector<cv::Mat> rv, tv;
    double rms = cv::calibrateCamera(l->object, l->image, l->size, K, D, rv, tv);
    c->fx = K.at<double>(0, 0); c->fy = K.at<double>(1, 1);
    c->cx = K.at<double>(0, 2); c->cy = K.at<double>(1, 2);
    D = D.reshape(1, 1);
    c->k1 = D.at<double>(0); c->k2 = D.at<double>(1);
    c->p1 = D.at<double>(2); c->p2 = D.at<double>(3); c->k3 = D.at<double>(4);
    c->width = l->size.width;
    c->height = l->size.height;
    c->radius_scale = 1;
    return rms;
} catch (const cv::Exception &) { return -1; }

extern "C" double hl_place_camera(const uint8_t *gray, int stride, double spacing, HLCamera *c) try {
    cv::Mat img(c->height, c->width, CV_8U, const_cast<uint8_t *>(gray), stride);
    cv::aruco::DetectorParameters params;
    params.cornerRefinementMethod = cv::aruco::CORNER_REFINE_SUBPIX;
    params.minMarkerPerimeterRate = 0.01;
    cv::aruco::ArucoDetector detector(dictionary(), params);
    std::vector<std::vector<cv::Point2f>> corners;
    std::vector<int> ids;
    detector.detectMarkers(img, corners, ids);
    int tee = -1, front = -1;
    for (size_t i = 0; i < ids.size(); i++) {
        if (ids[i] == kTeeMarker) tee = (int)i;
        if (ids[i] == kFrontMarker) front = (int)i;
    }
    if (tee < 0) return -1;
    if (front < 0) return -2;
    std::vector<cv::Point3f> obj;
    ground_corners(0, obj);
    ground_corners(spacing, obj);
    std::vector<cv::Point2f> pts(corners[tee]);
    pts.insert(pts.end(), corners[front].begin(), corners[front].end());
    cv::Mat K = matrix(*c), D = distortion(*c), rv, tv, R;
    if (!cv::solvePnP(obj, pts, K, D, rv, tv, false, cv::SOLVEPNP_IPPE)) return -3;
    cv::solvePnP(obj, pts, K, D, rv, tv, true, cv::SOLVEPNP_ITERATIVE);
    cv::Rodrigues(rv, R);
    for (int i = 0; i < 9; i++) c->R[i] = R.at<double>(i / 3, i % 3);
    for (int i = 0; i < 3; i++) c->t[i] = tv.at<double>(i);
    std::vector<cv::Point2f> back;
    cv::projectPoints(obj, rv, tv, K, D, back);
    double sum = 0;
    for (size_t i = 0; i < pts.size(); i++) sum += (pts[i] - back[i]).dot(pts[i] - back[i]);
    return std::sqrt(sum / pts.size());
} catch (const cv::Exception &) { return -3; }

/// The resting ball near a point: brighter than the median of its neighbourhood.
static bool ball_near(const uint8_t *gray, int stride, const HLCamera *c, double cu, double cv_, Blob &out) {
    int R = 60, x0 = std::max(0, (int)cu - R), y0 = std::max(0, (int)cv_ - R);
    int x1 = std::min(c->width, (int)cu + R), y1 = std::min(c->height, (int)cv_ + R);
    if (x1 - x0 < 20 || y1 - y0 < 20) return false;
    std::vector<uint8_t> values;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) values.push_back(gray[y * stride + x]);
    std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
    std::vector<uint8_t> bg((size_t)c->width * c->height, values[values.size() / 2]);
    bool found = false;
    for (const Blob &b : find_blobs(gray, stride, bg.data(), c->width, c->height, x0, y0, x1, y1))
        if (std::hypot(b.u - cu, b.v - cv_) < 30 && (!found || b.r > out.r)) { out = b; found = true; }
    return found;
}

extern "C" double hl_tee_shift(const uint8_t *gray, int stride, const HLCamera *c, const double tee[3]) {
    double u, v;
    Blob b;
    if (!hl_project(c, tee, &u, &v, nullptr) || !ball_near(gray, stride, c, u, v, b)) return -1;
    return std::hypot(b.u - u, b.v - v);
}

extern "C" int hl_find_tee(const uint8_t *gray, int stride, double cu, double cv_, HLCamera *c, double tee[3]) {
    Blob ball, *best = &ball;
    if (!ball_near(gray, stride, c, cu, cv_, ball)) return 0;
    // The tee stands on the origin, so only the height is unknown.
    double error = 1e9;
    for (double z = 0.2; z < 1.5; z += 0.001) {
        double w[3] = {0, 0, z}, u, v;
        if (!hl_project(c, w, &u, &v, nullptr)) continue;
        double d = std::hypot(u - best->u, v - best->v);
        if (d < error) { error = d; tee[2] = z; }
    }
    if (error > 25) return 0;   // tee is not where the marker was
    tee[0] = tee[1] = 0;
    double u, v, depth;
    hl_project(c, tee, &u, &v, &depth);
    double expected = c->fx * kBallRadius / depth;
    double scale = best->r / expected;
    if (scale < 0.75 || scale > 1.35) return 0;
    c->radius_scale = scale;
    return 1;
}

namespace {

/// Render a flat print as seen by a camera.
void paste(cv::Mat &scene, const cv::Mat &print, const std::vector<cv::Point2f> &quad) {
    float w = (float)print.cols, h = (float)print.rows;
    std::vector<cv::Point2f> from = {{0, 0}, {w, 0}, {w, h}, {0, h}};
    cv::Mat H = cv::getPerspectiveTransform(from, quad), warped, mask;
    cv::warpPerspective(print, warped, H, scene.size(), cv::INTER_AREA);
    cv::warpPerspective(cv::Mat(print.size(), CV_8U, cv::Scalar(255)), mask, H, scene.size());
    warped.copyTo(scene, mask > 200);
}

} // namespace

extern "C" int hl_calibration_test(double *lens_pct, double *angle_deg, double *pos_mm) {
    const double eye[3] = {0.8, -2.4, 1.8}, look[3] = {0.9, 0, 0.6};
    HLCamera truth = hl_camera_look_at(eye, look, 70, 1280, 720);
    cv::Mat K = matrix(truth);

    HLLens *lens = hl_lens_create(1280, 720);
    cv::Mat board(1000, 1400, CV_8U);
    hl_print_pixels(HL_PRINT_LENS_BOARD, board.data, 1400, 1000);
    float bw = HL_BOARD_COLS * HL_BOARD_SQUARE, bh = HL_BOARD_ROWS * HL_BOARD_SQUARE;
    std::vector<cv::Point3f> sheet = {{0, 0, 0}, {bw, 0, 0}, {bw, bh, 0}, {0, bh, 0}};
    for (int i = 0; i < 14; i++) {
        double rv[3] = {0.5 * std::sin(i * 1.7), 0.5 * std::cos(i * 2.3), 0.2 * std::sin(i)};
        double tv[3] = {-0.12 + 0.13 * std::sin(i * 2.1), -0.09 + 0.07 * std::cos(i * 1.3), 0.42 + 0.02 * i};
        std::vector<cv::Point2f> quad;
        cv::projectPoints(sheet, cv::Mat(3, 1, CV_64F, rv), cv::Mat(3, 1, CV_64F, tv), K, cv::noArray(), quad);
        cv::Mat img(720, 1280, CV_8U, cv::Scalar(190));
        paste(img, board, quad);
        hl_lens_add(lens, img.data, (int)img.step);
    }
    HLCamera found = truth;
    double rms = hl_lens_solve(lens, &found);
    hl_lens_destroy(lens);
    *lens_pct = rms < 0 ? 100 : 100 * std::fabs(found.fx - truth.fx) / truth.fx;

    // Render at 4x and average down, as a real lens and sensor would.
    cv::Mat big(720 * 4, 1280 * 4, CV_8U, cv::Scalar(120)), floor;
    for (int k = 0; k < 2; k++) {
        cv::Mat page(720, 720, CV_8U, cv::Scalar(235));   // white margin around the marker
        cv::Mat inner(600, 600, CV_8U);
        hl_print_pixels(k ? HL_PRINT_FRONT_MARKER : HL_PRINT_TEE_MARKER, inner.data, 600, 600);
        inner.copyTo(page(cv::Rect(60, 60, 600, 600)));
        std::vector<cv::Point3f> c;
        ground_corners(0, c);
        std::vector<cv::Point2f> quad;
        for (auto &p : c) {
            double w[3] = {p.x * 1.2 + k * 1.0, p.y * 1.2, 0}, u, v;
            hl_project(&truth, w, &u, &v, nullptr);
            quad.push_back({(float)(u * 4 + 1.5), (float)(v * 4 + 1.5)});
        }
        paste(big, page, quad);
    }
    cv::resize(big, floor, cv::Size(1280, 720), 0, 0, cv::INTER_AREA);
    HLCamera placed = truth;
    for (double &r : placed.R) r = 0;
    double err = hl_place_camera(floor.data, (int)floor.step, 1.0, &placed);
    *angle_deg = 180;
    *pos_mm = 1e6;
    if (err >= 0) {
        double trace = 0, d2 = 0;
        for (int i = 0; i < 9; i++) trace += placed.R[i] * truth.R[i];
        *angle_deg = std::acos(std::clamp((trace - 1) / 2, -1.0, 1.0)) * 180 / kPi;
        for (int j = 0; j < 3; j++) { // camera centre = -R^T t
            double a = 0, b = 0;
            for (int i = 0; i < 3; i++) { a -= placed.R[i * 3 + j] * placed.t[i]; b -= truth.R[i * 3 + j] * truth.t[i]; }
            d2 += (a - b) * (a - b);
        }
        *pos_mm = std::sqrt(d2) * 1000;
    }
    return *lens_pct < 1.5 && *angle_deg < 0.5 && *pos_mm < 25;
}
