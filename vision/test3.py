"""
test3.py — 五角星 + 圆形检测识别（无串口、无中心点）
算法流水线：高斯滤波 → Canny → 膨胀 → 找轮廓 → 取最大 → 画线
"""
import cv2
import numpy as np
from xiapilang_tools import detect_cameras, WebStreamer

# ============================================================
#  可调参数
# ============================================================
CANNY_LOW = 50          # Canny 低阈值
CANNY_HIGH = 150        # Canny 高阈值
DILATE_ITER = 2         # 膨胀迭代次数
MIN_AREA = 1000         # 最小轮廓面积


def detect_largest_contour(gray_frame):
    """
    检测画面中面积最大的轮廓，用线条画出

    返回:
        annotated: 标注了检测结果的 BGR 图像
    """
    annotated = cv2.cvtColor(gray_frame, cv2.COLOR_GRAY2BGR)

    # ===== 第 1 步：高斯滤波 =====
    img_blur = cv2.GaussianBlur(gray_frame, (5, 5), 0)

    # ===== 第 2 步：Canny 边缘检测 =====
    img_canny = cv2.Canny(img_blur, CANNY_LOW, CANNY_HIGH)

    # ===== 第 3 步：形态学膨胀 + 找轮廓 =====
    kernel = np.ones((3, 3), np.uint8)
    img_dilate = cv2.dilate(img_canny, kernel, iterations=DILATE_ITER)
    contours, _ = cv2.findContours(
        img_dilate, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE
    )

    # ===== 第 4 步：取面积最大的轮廓，用线条画出 =====
    best_cnt = None
    best_area = 0

    for cnt in contours:
        area = cv2.contourArea(cnt)
        if area < MIN_AREA:
            continue
        if area > best_area:
            best_area = area
            best_cnt = cnt

    if best_cnt is not None:
        # 绿色线条画出轮廓
        cv2.drawContours(annotated, [best_cnt], -1, (0, 255, 0), 2)
        cv2.putText(annotated, f"Area: {int(best_area)}",
                    (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 0), 2)
    else:
        cv2.putText(annotated, "No contour found",
                    (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 0, 255), 2)

    return annotated


if __name__ == "__main__":
    import time
    detect_cameras()
    cap = cv2.VideoCapture(9, cv2.CAP_V4L2)
    streamer = WebStreamer(port=8080)

    print("\n[test3] 最大轮廓检测（无串口）")
    print("  视频流1: 原图")
    print("  视频流2: 灰度图 + 最大轮廓线条")
    print("  浏览器打开 http://localhost:8080")
    print("  按 Ctrl+C 退出\n")

    fps_t0 = time.time()
    fps_cnt = 0
    fps_val = 0.0

    try:
        while True:
            ret, frame = cap.read()
            if not ret:
                continue

            gray_frame = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
            result = detect_largest_contour(gray_frame)

            # ---- FPS 计算 ----
            fps_cnt += 1
            if fps_cnt % 30 == 0:
                t1 = time.time()
                fps_val = 30.0 / (t1 - fps_t0 + 0.001)
                fps_t0 = t1

            # ---- 叠加 FPS 到两路画面 ----
            fps_str = f"FPS:{fps_val:.1f}"
            cv2.putText(frame, fps_str, (frame.shape[1] - 120, 25),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 255), 2)
            cv2.putText(result, fps_str, (result.shape[1] - 120, 25),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 255), 2)

            # 通道0：原始彩色画面
            streamer.update_frame(0, frame)

            # 通道1：灰度图 + 轮廓线条
            streamer.update_frame(1, result)

    except KeyboardInterrupt:
        print("\n[test3] 用户中断，正在退出...")
    finally:
        cap.release()
        streamer.stop()
