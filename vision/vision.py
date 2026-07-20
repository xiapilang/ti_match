import cv2
import numpy as np
import serial

# ============================================================
# 可调参数（标在代码头部）
# ============================================================
# --- 透视变换目标图像尺寸 ---
TARGET_WIDTH_MM = 297     # 目标图像物理宽度 (mm)，A4纸=297
TARGET_HEIGHT_MM = 210    # 目标图像物理高度 (mm)，A4纸=210
PIXELS_PER_MM = 2         # 像素密度 (px/mm)，越大输出图越清晰

# --- 性能优化参数 ---
DETECT_INTERVAL = 1        # 隔帧检测间隔：1=每帧检测，N=每N帧检测一次
CONTOUR_TOP_N = 10        # 轮廓筛选：只检查面积最大的前N个轮廓，其余跳过

# --- 串口通信参数（泰山派 → MSPM0G3507） ---
SERIAL_PORT = '/dev/ttyS3'   # 串口设备
SERIAL_BAUD = 115200         # 波特率（需与MSPM0侧一致）
FRAME_HEADER = 0xA5          # 帧头（需与MSPM0侧一致）

# --- 运行模式 ---
HEADLESS = True              # True=无头模式(无显示器)，False=本地imshow预览


def sort_corners(corners):
    """
    智能角点排序：将任意顺序的四个角点排为 左上→右上→右下→左下

    原理:
        1. 计算重心作为极坐标原点
        2. 计算每个角点相对重心的极角
        3. 从最接近225°(5π/4)的角点开始顺时针排列
        4. 用Y坐标分组+XY坐标排序进行二次校验
    """
    pts = corners.reshape(4, 2).astype(np.float32)
    centroid = np.mean(pts, axis=0)

    angles = []
    for pt in pts:
        angle = np.arctan2(pt[1] - centroid[1], pt[0] - centroid[0])
        angles.append(angle)

    angles = [(a + 2 * np.pi) % (2 * np.pi) for a in angles]
    sorted_indices = np.argsort(angles)

    target_angle = 5 * np.pi / 4
    best_start_idx = 0
    min_diff = float('inf')
    for i, idx in enumerate(sorted_indices):
        diff = abs(angles[idx] - target_angle)
        diff = min(diff, 2 * np.pi - diff)
        if diff < min_diff:
            min_diff = diff
            best_start_idx = i

    ordered = []
    for i in range(4):
        idx = sorted_indices[(best_start_idx + i) % 4]
        ordered.append(pts[idx])
    ordered = np.array(ordered, dtype=np.float32)

    y_mean = np.mean(ordered[:, 1])
    top_mask = ordered[:, 1] <= y_mean
    bottom_mask = ordered[:, 1] > y_mean

    if np.sum(top_mask) >= 2 and np.sum(bottom_mask) >= 2:
        top_pts = ordered[top_mask]
        bottom_pts = ordered[bottom_mask]
        top_sorted = top_pts[np.argsort(top_pts[:, 0])]
        bottom_sorted = bottom_pts[np.argsort(bottom_pts[:, 0])]
        if len(top_sorted) == 2 and len(bottom_sorted) == 2:
            ordered = np.array([
                top_sorted[0],
                top_sorted[1],
                bottom_sorted[1],
                bottom_sorted[0]
            ], dtype=np.float32)

    return ordered  # shape (4, 2), 顺序: TL→TR→BR→BL


def detect_largest_rectangle(gray_frame, canny_low=50, canny_high=150,
                              dilate_iter=2, min_area=2000):
    """
    检测画面中最大的凸四边形

    识别流程:
        1. 高斯滤波      cv2.GaussianBlur
        2. Canny边缘检测  cv2.Canny
        3. 形态学膨胀     cv2.dilate
        4. 轮廓查找      cv2.findContours
        5. 面积排序 + 只检查前N个 → 取最大的凸四边形

    返回:
        annotated_frame:  标注了检测框的BGR图像
        sorted_corners:   排序后的四角点 (4,2) float32，TL→TR→BR→BL
                          未检测到时为 None
    """
    annotated = cv2.cvtColor(gray_frame, cv2.COLOR_GRAY2BGR)

    img_blur = cv2.GaussianBlur(gray_frame, (5, 5), 0)
    img_canny = cv2.Canny(img_blur, canny_low, canny_high)

    kernel = np.ones((3, 3), np.uint8)
    img_dilate = cv2.dilate(img_canny, kernel, iterations=dilate_iter)
    contours, _ = cv2.findContours(img_dilate, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)

    # ---- 轮廓筛选优化：按面积排序，只检查前 CONTOUR_TOP_N 个 ----
    if len(contours) == 0:
        cv2.putText(annotated, "No rectangle found",
                    (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 0, 255), 2)
        return annotated, None, None

    # 计算面积并排序（降序），取前N个
    contours_with_area = [(cv2.contourArea(c), c) for c in contours]
    contours_with_area.sort(key=lambda x: x[0], reverse=True)  # 大面积在前
    top_contours = [c for _, c in contours_with_area[:CONTOUR_TOP_N]]

    best_approx = None
    best_area = 0

    for cnt in top_contours:
        area = cv2.contourArea(cnt)  # 重新计算一次（精确值），或直接用上面缓存的
        if area < min_area:
            continue

        epsilon = 0.02 * cv2.arcLength(cnt, True)
        approx = cv2.approxPolyDP(cnt, epsilon, True)

        if len(approx) != 4 or not cv2.isContourConvex(approx):
            continue

        _, _, w, h = cv2.boundingRect(approx)
        aspect = w / h if h > 0 else 0
        if aspect < 0.2 or aspect > 5.0:
            continue

        if area > best_area:
            best_area = area
            best_approx = approx

    # ---- 标注 ----
    if best_approx is not None:
        sorted_corners = sort_corners(best_approx)

        rot_rect = cv2.minAreaRect(best_approx.reshape(4, 2).astype(np.int32))
        box = cv2.boxPoints(rot_rect)
        box = np.int32(box)
        cv2.drawContours(annotated, [box], 0, (0, 255, 0), 2)

        for pt in sorted_corners.astype(np.int32):
            cv2.circle(annotated, tuple(pt), 5, (0, 255, 255), -1)

        labels = ['TL', 'TR', 'BR', 'BL']
        for i, pt in enumerate(sorted_corners.astype(np.int32)):
            cv2.putText(annotated, labels[i], tuple(pt + [8, -8]),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.45, (0, 255, 255), 1)

        rw, rh = int(rot_rect[1][0]), int(rot_rect[1][1])
        angle = rot_rect[2]
        cv2.putText(annotated, f"Source: {rw}x{rh} tilt={abs(angle):.0f}deg",
                    (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 0), 2)
    else:
        sorted_corners = None
        cv2.putText(annotated, "No rectangle found",
                    (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 0, 255), 2)

    # 计算中心点
    if sorted_corners is not None:
        center_pt = tuple(np.mean(sorted_corners, axis=0).astype(np.int32))
        # 在标注图上画红色实心中心点
        cv2.circle(annotated, center_pt, 6, (0, 0, 255), -1)
        cv2.putText(annotated, f"Center: {center_pt}", (center_pt[0] + 10, center_pt[1] - 10),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.4, (0, 0, 255), 1)
    else:
        center_pt = None

    return annotated, sorted_corners, center_pt


def compute_center_from_corners(corners):
    """从四角点计算中心点坐标（供外部调用，如 test1_streamer.py）"""
    return tuple(np.mean(corners, axis=0).astype(np.int32))


def transform_point(point, M):
    """使用透视变换矩阵将点从原图映射到校正图坐标"""
    pt = np.array([[[point[0], point[1]]]], dtype=np.float32)
    transformed = cv2.perspectiveTransform(pt, M)
    return tuple(transformed[0, 0].astype(np.int32))


def apply_perspective_transform(src_image, src_corners, target_w_px, target_h_px):
    """
    对图像进行透视变换，将倾斜矩形校正为标准正视图

    参数:
        src_image:     原始图像 (BGR或灰度)
        src_corners:   源四角点 (4,2)，顺序 TL→TR→BR→BL
        target_w_px:   目标图像宽度 (像素)
        target_h_px:   目标图像高度 (像素)

    返回:
        corrected: 校正后的图像
    """
    dst_corners = np.array([
        [0, 0],
        [target_w_px - 1, 0],
        [target_w_px - 1, target_h_px - 1],
        [0, target_h_px - 1]
    ], dtype=np.float32)

    src = src_corners.astype(np.float32)
    M = cv2.getPerspectiveTransform(src, dst_corners)
    corrected = cv2.warpPerspective(src_image, M, (target_w_px, target_h_px))

    cv2.rectangle(corrected, (0, 0), (target_w_px - 1, target_h_px - 1), (0, 255, 0), 2)
    cv2.putText(corrected, f"Corrected: {target_w_px}x{target_h_px}",
                (10, 22), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (0, 255, 0), 2)
    cv2.putText(corrected, f"Target: {TARGET_WIDTH_MM}x{TARGET_HEIGHT_MM}mm @{PIXELS_PER_MM}px/mm",
                (10, 44), cv2.FONT_HERSHEY_SIMPLEX, 0.4, (200, 200, 200), 1)

    return corrected


if __name__ == "__main__":
    """
    vision.py  —  泰山派 RK3566 无头视觉识别 + 串口传输
    如需查看画面：浏览器打开 http://<板子IP>:8080（需另运行 vision_streamer.py）
    """
    from xiapilang_tools import detect_cameras

    TARGET_W_PX = int(TARGET_WIDTH_MM * PIXELS_PER_MM)
    TARGET_H_PX = int(TARGET_HEIGHT_MM * PIXELS_PER_MM)
    TARGET_CX_PX = TARGET_W_PX / 2.0
    TARGET_CY_PX = TARGET_H_PX / 2.0

    detect_cameras()
    cap = cv2.VideoCapture(9, cv2.CAP_V4L2)
    if not cap.isOpened():
        print("[vision] 错误: 无法打开摄像头 /dev/video9")
        exit(1)

    # 打开串口
    ser = serial.Serial(SERIAL_PORT, SERIAL_BAUD, timeout=0.1, write_timeout=0)
    print(f"\n[vision] 串口已打开: {SERIAL_PORT} @ {SERIAL_BAUD}")

    print(f"\n[vision] 泰山派无头视觉识别 + 串口传输")
    print(f"  目标尺寸: {TARGET_WIDTH_MM}mm x {TARGET_HEIGHT_MM}mm  →  {TARGET_W_PX}px x {TARGET_H_PX}px")
    print(f"  隔帧检测: 每 {DETECT_INTERVAL} 帧检测一次")
    print(f"  轮廓筛选: 只检查前 {CONTOUR_TOP_N} 个最大轮廓")
    print(f"  串口: {SERIAL_PORT} @ {SERIAL_BAUD} bps")
    print(f"  帧头: 0x{FRAME_HEADER:02X}  帧长: 5字节")
    print(f"  按 Ctrl+C 退出\n")

    # ---- 隔帧检测状态 ----
    frame_count = 0
    cached_corners = None
    cached_center = None
    cached_M = None
    cached_M_inv = None
    send_count = 0  # 串口发送计数

    # 无头模式跳过 cv2.imshow
    if not HEADLESS:
        cv2.namedWindow("vision - Detection", cv2.WINDOW_NORMAL)

    try:
        while True:
            ret, frame = cap.read()
            if not ret:
                continue

            frame_count += 1
            gray_frame = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)

            # ---- 隔帧检测 ----
            do_detect = (frame_count % DETECT_INTERVAL == 0)

            if do_detect:
                _, src_corners, center_pt = detect_largest_rectangle(gray_frame)
                if src_corners is not None:
                    cached_corners = src_corners
                    cached_center = center_pt
                    dst = np.array([
                        [0, 0],
                        [TARGET_W_PX - 1, 0],
                        [TARGET_W_PX - 1, TARGET_H_PX - 1],
                        [0, TARGET_H_PX - 1]
                    ], dtype=np.float32)
                    cached_M = cv2.getPerspectiveTransform(
                        src_corners.astype(np.float32), dst
                    )
                    cached_M_inv = cv2.getPerspectiveTransform(
                        dst, src_corners.astype(np.float32)
                    )
                    # 首次检测成功时打印提示
                    if send_count == 0:
                        print(f"[vision] 首次检测成功！开始发送坐标到串口...")
            else:
                src_corners = cached_corners
                center_pt = cached_center

            # ---- 串口发送偏移：校正图几何中心 → M_inv 映射回原图 → 与原图中心做差 ----
            if cached_M_inv is not None:
                corr_center = (TARGET_CX_PX, TARGET_CY_PX)
                mapped = transform_point(corr_center, cached_M_inv)
                cx = frame.shape[1] / 2.0
                cy = frame.shape[0] / 2.0
                dx_px = cx - mapped[0]
                dy_px = cy - mapped[1]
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

            # ---- 非无头模式: cv2.imshow 预览 ----
            if not HEADLESS:
                display = frame.copy()
                if src_corners is not None:
                    pts = src_corners.astype(np.int32).reshape(-1, 1, 2)
                    cv2.polylines(display, [pts], True, (0, 255, 0), 2)
                    if center_pt is not None:
                        cv2.circle(display, center_pt, 7, (0, 0, 255), -1)
                cv2.putText(display, f"Frame:{frame_count} Sent:{send_count}",
                            (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.5, (0, 255, 0), 1)
                cv2.imshow("vision - Detection", display)
                if cv2.waitKey(1) & 0xFF == ord('q'):
                    break

            # ---- 每100帧打印一次状态 ----
            if frame_count % 100 == 0 and center_pt is not None:
                print(f"[vision] F#{frame_count} 中心:({center_pt[0]},{center_pt[1]})  已发送:{send_count}")

    except KeyboardInterrupt:
        print("\n[vision] 用户中断，正在退出...")
    finally:
        ser.close()
        cap.release()
        if not HEADLESS:
            cv2.destroyAllWindows()
        print(f"[vision] 共发送 {send_count} 帧数据，串口已关闭，程序退出")
