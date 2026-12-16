#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <iostream>
#include <stdexcept>

static void expect(bool value, const char* name) {
    if (!value) throw std::runtime_error(name);
    std::cout << "PASS " << name << "\n";
}

int main() {
    try {
        expect(CV_VERSION_MAJOR == 4 && CV_VERSION_MINOR == 14, "version");
        cv::Mat gray(4, 4, CV_8UC1, cv::Scalar(128)), dst;
        double threshold = cv::threshold(gray, dst, 0, 255, cv::THRESH_BINARY | cv::THRESH_OTSU);
        expect(threshold == 0 && cv::countNonZero(dst) == 16, "otsu-constant");
        cv::Mat split(20, 20, CV_8UC1, cv::Scalar(0));
        split.colRange(10, 20).setTo(255);
        cv::threshold(split, dst, 0, 255, cv::THRESH_BINARY | cv::THRESH_OTSU);
        expect(cv::countNonZero(dst) == 200, "otsu-bimodal");
        cv::adaptiveThreshold(gray, dst, 255, cv::ADAPTIVE_THRESH_MEAN_C, cv::THRESH_BINARY, 3, 0);
        expect(cv::countNonZero(dst) == 0, "adaptive-equality");
        cv::Mat padded(8, 11, CV_8UC3, cv::Scalar(0, 0, 255));
        cv::Mat roi = padded(cv::Rect(2, 1, 5, 4));
        cv::cvtColor(roi, dst, cv::COLOR_BGR2GRAY);
        expect(!roi.isContinuous() && dst.rows == 4 && dst.cols == 5 && dst.at<unsigned char>(0, 0) == 76, "strided-bgr");
        for (int i=0; i<200; ++i) {
            cv::adaptiveThreshold(split, dst, 255, cv::ADAPTIVE_THRESH_MEAN_C, cv::THRESH_BINARY, 3, 2);
            if (dst.empty() || dst.type() != CV_8UC1) return 2;
        }
        expect(true, "repeat-200");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
