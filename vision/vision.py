import cv2
import numpy as np

# ============================================================
# 可调参数（标在代码头部）
# ============================================================
# --- 透视变换目标图像尺寸 ---
TARGET_WIDTH_MM = 297     # 目标图像物理宽度 (mm)，A4纸=297
TARGET_HEIGHT_MM = 210    # 目标图像物理高度 (mm)，A4纸=210
PIXELS_PER_MM = 2         # 像素密度 (px/mm)，越大输出图越清晰

# --- 性能优化参数 ---
DETECT_INTERVAL = 5       # 隔帧检测间隔：每N帧做一次完整检测，中间帧复用上一帧的变换矩阵
CONTOUR_TOP_N = 10        # 轮廓筛选：只检查面积最大的前N个轮廓，其余跳过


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
    test1.py 本地运行模式：只检测不推流，结果通过 cv2.imshow 显示
    如需网页推流，请运行 test1_streamer.py
    """
    from xiapilang_tools import detect_cameras

    TARGET_W_PX = int(TARGET_WIDTH_MM * PIXELS_PER_MM)
    TARGET_H_PX = int(TARGET_HEIGHT_MM * PIXELS_PER_MM)

    detect_cameras()
    cap = cv2.VideoCapture(9, cv2.CAP_V4L2)

    print(f"\n[test1] 本地检测模式（无推流）")
    print(f"  目标尺寸: {TARGET_WIDTH_MM}mm x {TARGET_HEIGHT_MM}mm  →  {TARGET_W_PX}px x {TARGET_H_PX}px")
    print(f"  隔帧检测: 每 {DETECT_INTERVAL} 帧检测一次")
    print(f"  轮廓筛选: 只检查前 {CONTOUR_TOP_N} 个最大轮廓")
    print(f"  按 'q' 或 Ctrl+C 退出\n")

    # ---- 隔帧检测状态 ----
    frame_count = 0
    cached_corners = None   # 缓存上一次检测到的角点
    cached_center = None    # 缓存上一次检测到的中心点（原图坐标）
    cached_M = None         # 缓存上一次的透视变换矩阵

    cv2.namedWindow("test1 - Original + Detection", cv2.WINDOW_NORMAL)
    cv2.resizeWindow("test1 - Original + Detection", 640, 480)
    cv2.namedWindow("test1 - Perspective Corrected", cv2.WINDOW_NORMAL)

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
                # 完整检测
                annotated, src_corners, center_pt = detect_largest_rectangle(gray_frame)
                if src_corners is not None:
                    cached_corners = src_corners
                    cached_center = center_pt
                    # 预计算变换矩阵，后续帧复用
                    dst = np.array([
                        [0, 0],
                        [TARGET_W_PX - 1, 0],
                        [TARGET_W_PX - 1, TARGET_H_PX - 1],
                        [0, TARGET_H_PX - 1]
                    ], dtype=np.float32)
                    cached_M = cv2.getPerspectiveTransform(
                        src_corners.astype(np.float32), dst
                    )
                else:
                    # 检测失败时不清除缓存，继续用上一帧的结果
                    pass
            else:
                # 复用上一帧的检测结果
                src_corners = cached_corners
                center_pt = cached_center
                annotated = None  # 中间帧不生成标注图

            # ---- 原图 + 检测标注 ----
            display_original = frame.copy()
            if src_corners is not None:
                pts = src_corners.astype(np.int32).reshape(-1, 1, 2)
                cv2.polylines(display_original, [pts], True, (0, 255, 0), 2)
                for pt in src_corners.astype(np.int32):
                    cv2.circle(display_original, tuple(pt), 5, (0, 255, 255), -1)
                # 红色实心中心点
                if center_pt is not None:
                    cv2.circle(display_original, center_pt, 7, (0, 0, 255), -1)
                    cv2.circle(display_original, center_pt, 9, (255, 255, 255), 1)  # 白色外圈凸显
                status = "DETECT" if do_detect else "CACHED"
                cv2.putText(display_original, f"Rect {status} (frame {frame_count})",
                            (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.6,
                            (0, 255, 0) if do_detect else (0, 200, 255), 2)
            else:
                cv2.putText(display_original, "No rectangle",
                            (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 0, 255), 2)

            cv2.imshow("test1 - Original + Detection", display_original)

            # ---- 透视校正图 ----
            if cached_M is not None and center_pt is not None:
                corrected = cv2.warpPerspective(
                    frame, cached_M, (TARGET_W_PX, TARGET_H_PX)
                )
                cv2.rectangle(corrected, (0, 0),
                              (TARGET_W_PX - 1, TARGET_H_PX - 1), (0, 255, 0), 2)
                cv2.putText(corrected, f"Corrected {TARGET_W_PX}x{TARGET_H_PX}",
                            (10, 22), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (0, 255, 0), 2)
                # 将中心点映射到校正图坐标并绘制红色实心圆
                center_in_corrected = transform_point(center_pt, cached_M)
                cv2.circle(corrected, center_in_corrected, 6, (0, 0, 255), -1)
                cv2.circle(corrected, center_in_corrected, 8, (255, 255, 255), 1)
                cv2.putText(corrected, f"Center: {center_in_corrected}",
                            (center_in_corrected[0] + 12, center_in_corrected[1] - 10),
                            cv2.FONT_HERSHEY_SIMPLEX, 0.4, (0, 0, 255), 1)
                cv2.imshow("test1 - Perspective Corrected", corrected)
            elif cached_M is not None:
                corrected = cv2.warpPerspective(
                    frame, cached_M, (TARGET_W_PX, TARGET_H_PX)
                )
                cv2.rectangle(corrected, (0, 0),
                              (TARGET_W_PX - 1, TARGET_H_PX - 1), (0, 255, 0), 2)
                cv2.putText(corrected, f"Corrected {TARGET_W_PX}x{TARGET_H_PX}",
                            (10, 22), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (0, 255, 0), 2)
                cv2.imshow("test1 - Perspective Corrected", corrected)

            key = cv2.waitKey(1) & 0xFF
            if key == ord('q'):
                break

    except KeyboardInterrupt:
        print("\n[test1] 用户中断，正在退出...")
    finally:
        cap.release()
        cv2.destroyAllWindows()
