"""
test1_streamer.py — 网页推流专用
使用 test1.py 的检测算法 + xiapilang_tools.py 的 WebStreamer
"""

import cv2
import numpy as np
from xiapilang_tools import detect_cameras, WebStreamer
from test1 import (
    sort_corners,
    detect_largest_rectangle,
    apply_perspective_transform,
    compute_center_from_corners,
    transform_point,
    TARGET_WIDTH_MM,
    TARGET_HEIGHT_MM,
    PIXELS_PER_MM,
    DETECT_INTERVAL,
    CONTOUR_TOP_N
)

# 计算目标图像像素尺寸
TARGET_W_PX = int(TARGET_WIDTH_MM * PIXELS_PER_MM)
TARGET_H_PX = int(TARGET_HEIGHT_MM * PIXELS_PER_MM)


def generate_placeholder(w, h, text="No rectangle detected"):
    """生成等待占位图"""
    placeholder = np.zeros((h, w, 3), dtype=np.uint8)
    placeholder[:] = (30, 30, 30)
    cv2.rectangle(placeholder, (10, 10), (w - 11, h - 11), (80, 80, 80), 2)
    cv2.putText(placeholder, text, (w // 2 - 120, h // 2),
                cv2.FONT_HERSHEY_SIMPLEX, 0.7, (180, 180, 180), 2)
    return placeholder


if __name__ == "__main__":
    detect_cameras()
    cap = cv2.VideoCapture(9, cv2.CAP_V4L2)
    streamer = WebStreamer(port=8080)

    # 预计算目标角点（固定不变）
    dst_corners = np.array([
        [0, 0],
        [TARGET_W_PX - 1, 0],
        [TARGET_W_PX - 1, TARGET_H_PX - 1],
        [0, TARGET_H_PX - 1]
    ], dtype=np.float32)

    # ---- 隔帧检测状态 ----
    frame_count = 0
    cached_corners = None
    cached_center = None
    cached_M = None
    placeholder = generate_placeholder(TARGET_W_PX, TARGET_H_PX)

    print(f"\n[test1_streamer] 网页推流模式")
    print(f"  目标尺寸: {TARGET_WIDTH_MM}mm x {TARGET_HEIGHT_MM}mm  →  {TARGET_W_PX}px x {TARGET_H_PX}px")
    print(f"  隔帧检测: 每 {DETECT_INTERVAL} 帧检测一次")
    print(f"  轮廓筛选: 只检查前 {CONTOUR_TOP_N} 个最大轮廓")
    print(f"  浏览器打开 http://localhost:8080")
    print(f"  按 Ctrl+C 退出\n")

    try:
        while True:
            ret, frame = cap.read()
            if not ret:
                continue

            frame_count += 1
            gray_frame = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)

            # ---- 隔帧检测逻辑 ----
            do_detect = (frame_count % DETECT_INTERVAL == 1)

            if do_detect:
                _, src_corners, center_pt = detect_largest_rectangle(gray_frame)
                if src_corners is not None:
                    cached_corners = src_corners
                    cached_center = center_pt
                    cached_M = cv2.getPerspectiveTransform(
                        src_corners.astype(np.float32), dst_corners
                    )
            else:
                src_corners = cached_corners
                center_pt = cached_center

            # ---- 通道0：原始彩色画面 + 检测标注 + 中心点 → 网页"视频流 1" ----
            display_original = frame.copy()
            if src_corners is not None:
                pts = src_corners.astype(np.int32).reshape(-1, 1, 2)
                cv2.polylines(display_original, [pts], True, (0, 255, 0), 2)
                for pt in src_corners.astype(np.int32):
                    cv2.circle(display_original, tuple(pt), 5, (0, 255, 255), -1)
                # 红色实心中心点 + 白色外圈
                if center_pt is not None:
                    cv2.circle(display_original, center_pt, 7, (0, 0, 255), -1)
                    cv2.circle(display_original, center_pt, 9, (255, 255, 255), 1)
                status = "DETECT" if do_detect else "CACHED"
                cv2.putText(display_original, f"Rect {status}",
                            (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.6,
                            (0, 255, 0) if do_detect else (0, 200, 255), 2)
            else:
                cv2.putText(display_original, "No rectangle",
                            (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 0, 255), 2)
            streamer.update_frame(0, display_original)

            # ---- 通道1：透视校正 + 中心点 → 网页"视频流 2" ----
            if cached_M is not None and center_pt is not None:
                corrected = cv2.warpPerspective(
                    frame, cached_M, (TARGET_W_PX, TARGET_H_PX)
                )
                cv2.rectangle(corrected, (0, 0),
                              (TARGET_W_PX - 1, TARGET_H_PX - 1), (0, 255, 0), 2)
                cv2.putText(corrected, f"Corrected {TARGET_W_PX}x{TARGET_H_PX}",
                            (10, 22), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (0, 255, 0), 2)
                # 中心点映射到校正图坐标
                center_in_corrected = transform_point(center_pt, cached_M)
                cv2.circle(corrected, center_in_corrected, 6, (0, 0, 255), -1)
                cv2.circle(corrected, center_in_corrected, 8, (255, 255, 255), 1)
                cv2.putText(corrected, f"Center: {center_in_corrected}",
                            (center_in_corrected[0] + 12, center_in_corrected[1] - 10),
                            cv2.FONT_HERSHEY_SIMPLEX, 0.4, (0, 0, 255), 1)
                streamer.update_frame(1, corrected)
            elif cached_M is not None:
                corrected = cv2.warpPerspective(
                    frame, cached_M, (TARGET_W_PX, TARGET_H_PX)
                )
                cv2.rectangle(corrected, (0, 0),
                              (TARGET_W_PX - 1, TARGET_H_PX - 1), (0, 255, 0), 2)
                cv2.putText(corrected, f"Corrected {TARGET_W_PX}x{TARGET_H_PX}",
                            (10, 22), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (0, 255, 0), 2)
                streamer.update_frame(1, corrected)
            else:
                streamer.update_frame(1, placeholder)

    except KeyboardInterrupt:
        print("\n[test1_streamer] 用户中断，正在退出...")
    finally:
        cap.release()
        streamer.stop()
