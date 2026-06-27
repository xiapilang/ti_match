import cv2
import numpy as np
from xiapilang_tools import detect_cameras, WebStreamer


def detect_largest_rectangle(gray_frame, canny_low=50, canny_high=150,
                              dilate_iter=2, min_area=2000):
    """
    检测画面中最大的凸四边形（2025电赛E题 - 黑色矩形框检测）

    识别流程（按指定原理）:
        1. 高斯滤波      cv2.GaussianBlur    → 去除噪点
        2. Canny边缘检测  cv2.Canny           → 提取边缘
        3. 形态学膨胀     cv2.dilate          → 连接断裂边缘
        4. 轮廓查找      cv2.findContours    → 提取所有轮廓
        5. 筛选最大凸四边形                    → 仅保留面积最大的那个

    参数:
        gray_frame:   输入灰度图
        canny_low:    Canny低阈值
        canny_high:   Canny高阈值
        dilate_iter:  膨胀迭代次数
        min_area:     最小轮廓面积（过滤噪点）
    """
    display_frame = cv2.cvtColor(gray_frame, cv2.COLOR_GRAY2BGR)

    # ===== 第1步：高斯滤波（去除噪点） =====
    img_blur = cv2.GaussianBlur(gray_frame, (5, 5), 0)

    # ===== 第2步：Canny边缘检测 =====
    img_canny = cv2.Canny(img_blur, canny_low, canny_high)

    # ===== 第3步：形态学膨胀 + 寻找轮廓 =====
    kernel = np.ones((3, 3), np.uint8)
    img_dilate = cv2.dilate(img_canny, kernel, iterations=dilate_iter)

    contours, _ = cv2.findContours(img_dilate, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)

    # ===== 第4步：挑选最大的凸四边形轮廓 =====
    best_rect = None   # (x, y, w, h)
    best_area = 0

    for cnt in contours:
        area = cv2.contourArea(cnt)
        if area < min_area:
            continue

        # 多边形逼近
        epsilon = 0.02 * cv2.arcLength(cnt, True)
        approx = cv2.approxPolyDP(cnt, epsilon, True)

        # 必须是四边形 + 凸包
        if len(approx) != 4 or not cv2.isContourConvex(approx):
            continue

        x, y, w, h = cv2.boundingRect(approx)
        aspect = w / h if h > 0 else 0

        # 过滤过于细长的形状
        if aspect < 0.2 or aspect > 5.0:
            continue

        # 保留面积最大的
        if area > best_area:
            best_area = area
            best_rect = (x, y, w, h)

    # ===== 第5步：标注结果 =====
    if best_rect is not None:
        x, y, w, h = best_rect
        # 绿色检测框
        cv2.rectangle(display_frame, (x, y), (x + w, y + h), (0, 255, 0), 2)
        # 四个角点画圆标记
        for corner in [(x, y), (x + w, y), (x, y + h), (x + w, y + h)]:
            cv2.circle(display_frame, corner, 5, (0, 255, 255), -1)
        # 标注尺寸
        label = f"{w}x{h} area={best_area:.0f}"
        cv2.putText(display_frame, label, (x, y - 8),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.5, (0, 255, 0), 1)

        cv2.putText(display_frame, f"Largest Rect: {w}x{h}",
                    (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 255, 0), 2)
    else:
        cv2.putText(display_frame, "No rectangle found",
                    (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 0, 255), 2)

    return display_frame


if __name__ == "__main__":
    detect_cameras()
    cap = cv2.VideoCapture(9, cv2.CAP_V4L2)
    streamer = WebStreamer(port=8080)

    print("\n[test2] 2025电赛E题 - 黑色矩形框检测 (轴对齐版本)")
    print("  视频流1: 原始彩色画面")
    print("  视频流2: 灰度图 + boundingRect 矩形框检测标注")
    print("  浏览器打开 http://localhost:8080")
    print("  按 Ctrl+C 退出\n")

    try:
        while True:
            ret, frame = cap.read()
            if not ret:
                continue

            # 通道0：原始彩色画面 → 网页"视频流 1"
            streamer.update_frame(0, frame)

            # 通道1：灰度图 + 黑色矩形框检测 → 网页"视频流 2"
            gray_frame = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
            result_frame = detect_largest_rectangle(gray_frame)
            streamer.update_frame(1, result_frame)

    except KeyboardInterrupt:
        print("\n[test2] 用户中断，正在退出...")
    finally:
        cap.release()
        streamer.stop()
