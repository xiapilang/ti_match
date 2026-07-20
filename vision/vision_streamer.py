"""
test1_streamer.py — 网页推流专用
使用 test1.py 的检测算法 + xiapilang_tools.py 的 WebStreamer
"""

import cv2
import numpy as np
import serial
from xiapilang_tools import detect_cameras, WebStreamer
from vision import (
    sort_corners,
    detect_largest_rectangle,
    apply_perspective_transform,
    compute_center_from_corners,
    transform_point,
    TARGET_WIDTH_MM,
    TARGET_HEIGHT_MM,
    PIXELS_PER_MM,
    DETECT_INTERVAL,
    CONTOUR_TOP_N,
    SERIAL_PORT,
    SERIAL_BAUD,
    FRAME_HEADER
)

# 计算目标图像像素尺寸和中心点
TARGET_W_PX = int(TARGET_WIDTH_MM * PIXELS_PER_MM)
TARGET_H_PX = int(TARGET_HEIGHT_MM * PIXELS_PER_MM)
TARGET_CX_PX = TARGET_W_PX / 2.0   # 校正图中心 X (像素)
TARGET_CY_PX = TARGET_H_PX / 2.0   # 校正图中心 Y (像素)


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

    # 打开串口
    ser = serial.Serial(SERIAL_PORT, SERIAL_BAUD, timeout=0.1, write_timeout=0)
    print(f"[streamer] 串口已打开: {SERIAL_PORT} @ {SERIAL_BAUD}")

    # 预计算目标角点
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
    cached_corrected = None    # 缓存校正图，中间帧复用
    cached_center_corr = None  # 缓存校正坐标
    cached_M_inv = None        # 逆透视变换矩阵（校正图→原图）
    send_count = 0
    placeholder = generate_placeholder(TARGET_W_PX, TARGET_H_PX)

    print(f"\n[vision_streamer] 网页推流 + 串口传输")
    print(f"  目标尺寸: {TARGET_WIDTH_MM}mm x {TARGET_HEIGHT_MM}mm  →  {TARGET_W_PX}px x {TARGET_H_PX}px")
    print(f"  隔帧检测: 每 {DETECT_INTERVAL} 帧检测一次")
    print(f"  串口: {SERIAL_PORT} @ {SERIAL_BAUD} bps")
    print(f"  浏览器打开 http://localhost:8080")
    print(f"  按 Ctrl+C 退出\n")

    import time
    fps_t0 = time.time()
    fps_cnt = 0
    fps_val = 0.0

    try:
        while True:
            ret, frame = cap.read()
            if not ret:
                continue

            frame_count += 1
            fps_cnt += 1
            if fps_cnt % 30 == 0:
                t1 = time.time()
                fps_val = 30.0 / (t1 - fps_t0 + 0.001)
                fps_t0 = t1

            gray_frame = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)

            # ---- 隔帧检测 ----
            do_detect = (frame_count % DETECT_INTERVAL == 0)

            if do_detect:
                _, src_corners, center_pt = detect_largest_rectangle(gray_frame)
                if src_corners is not None:
                    cached_corners = src_corners
                    cached_center = center_pt
                    cached_M = cv2.getPerspectiveTransform(
                        src_corners.astype(np.float32), dst_corners
                    )
                    cached_M_inv = cv2.getPerspectiveTransform(
                        dst_corners, src_corners.astype(np.float32)
                    )
                    # 只在检测帧计算校正图和校正坐标（开销大）
                    cached_center_corr = transform_point(center_pt, cached_M)
                    cached_corrected = cv2.warpPerspective(
                        frame, cached_M, (TARGET_W_PX, TARGET_H_PX)
                    )
                    cv2.rectangle(cached_corrected, (0, 0),
                                  (TARGET_W_PX - 1, TARGET_H_PX - 1), (0, 255, 0), 2)
                    cv2.circle(cached_corrected, cached_center_corr, 6, (0, 0, 255), -1)
                    cv2.circle(cached_corrected, cached_center_corr, 8, (255, 255, 255), 1)
                    if send_count == 0:
                        print(f"[streamer] 首次检测成功！开始发送坐标到串口...")
            else:
                src_corners = cached_corners
                center_pt = cached_center

            # ---- 串口发送偏移：校正图几何中心 → M_inv 映射回原图 → 与原图中心做差 ----
            if cached_M_inv is not None:
                # 校正图的几何中心（目标真正的中心）
                corr_center = (TARGET_CX_PX, TARGET_CY_PX)
                # 映射回原始图像坐标系
                mapped = transform_point(corr_center, cached_M_inv)
                # 原始画面中心 = 摄像头光轴指向的位置
                orig_cx = frame.shape[1] / 2.0
                orig_cy = frame.shape[0] / 2.0
                dx_px = orig_cx - mapped[0]
                dy_px = orig_cy - mapped[1]
                dx_mm = int(round(dx_px / PIXELS_PER_MM * 10))
                dy_mm = int(round(dy_px / PIXELS_PER_MM * 10))
                dx_mm = max(-32768, min(32767, dx_mm))
                dy_mm = max(-32768, min(32767, dy_mm))
                packet = bytes([
                    FRAME_HEADER,
                    dx_mm & 0xFF,
                    (dx_mm >> 8) & 0xFF,
                    dy_mm & 0xFF,
                    (dy_mm >> 8) & 0xFF
                ])
                try:
                    ser.write(packet)
                    send_count += 1
                except (serial.SerialException, serial.SerialTimeoutException):
                    pass

            # ---- 通道0：原始彩色画面 + 检测标注 → 视频流1 ----
            display_original = frame.copy()
            if src_corners is not None:
                pts = src_corners.astype(np.int32).reshape(-1, 1, 2)
                cv2.polylines(display_original, [pts], True, (0, 255, 0), 2)
                for pt in src_corners.astype(np.int32):
                    cv2.circle(display_original, tuple(pt), 5, (0, 255, 255), -1)
                if center_pt is not None:
                    cv2.circle(display_original, center_pt, 7, (0, 0, 255), -1)
                    cv2.circle(display_original, center_pt, 9, (255, 255, 255), 1)
                status = f"S:{send_count}"
                cv2.putText(display_original, status,
                            (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.5, (0, 255, 0), 1)
            else:
                cv2.putText(display_original, "No rectangle",
                            (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 0, 255), 2)
            fps_str = f"FPS:{fps_val:.1f}"
            cv2.putText(display_original, fps_str,
                        (display_original.shape[1] - 120, 25),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 255), 2)
            streamer.update_frame(0, display_original)

            # ---- 通道1：透视校正图 → 视频流2（复用缓存，不每帧warpPerspective） ----
            if cached_corrected is not None:
                # 每帧更新标注文字（中心点坐标是缓存的，不额外计算）
                display = cached_corrected.copy()
                cv2.putText(display, f"Corrected {TARGET_W_PX}x{TARGET_H_PX}",
                            (10, 22), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (0, 255, 0), 2)
                if cached_M_inv is not None:
                    corr_center = (TARGET_CX_PX, TARGET_CY_PX)
                    mapped = transform_point(corr_center, cached_M_inv)
                    cx = frame.shape[1] / 2.0
                    cy = frame.shape[0] / 2.0
                    dx_px = cx - mapped[0]
                    dy_px = cy - mapped[1]
                    dx_mm = dx_px / PIXELS_PER_MM
                    dy_mm = dy_px / PIXELS_PER_MM
                    cv2.putText(display, f"dx:{dx_mm:+.1f}mm dy:{dy_mm:+.1f}mm",
                                (10, 34), cv2.FONT_HERSHEY_DUPLEX, 0.65, (0, 0, 255), 2)
                cv2.putText(display, f"FPS:{fps_val:.1f}",
                            (display.shape[1] - 120, 25),
                            cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 255), 2)
                streamer.update_frame(1, display)
            else:
                streamer.update_frame(1, placeholder)

    except KeyboardInterrupt:
        print("\n[streamer] 用户中断，正在退出...")
    finally:
        ser.close()
        cap.release()
        streamer.stop()
        print(f"[streamer] 共发送 {send_count} 帧，串口已关闭，程序退出")
