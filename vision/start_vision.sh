#!/bin/bash
# ============================================================
# start_vision.sh — 泰山派 RK3566 视觉识别开机自启脚本
# ============================================================
# 用法:
#   ./start_vision.sh           # 前台运行（调试用）
#   ./start_vision.sh &         # 后台运行
#   systemctl start vision      # 通过 systemd 服务启动
# ============================================================

# ---- 项目目录（根据实际路径修改） ----
PROJECT_DIR="/userdata/ti/vision"
#SCRIPT_NAME="vision.py"            # 本地显示模式（需 HDMI 显示器）
SCRIPT_NAME="vision_streamer.py"  # 网页推流模式（无头模式用这个）

# ---- Python 解释器 ----
PYTHON="/usr/bin/python3"

# ---- 日志文件 ----
LOG_DIR="${PROJECT_DIR}/logs"
mkdir -p "${LOG_DIR}"
LOG_FILE="${LOG_DIR}/vision_$(date +%Y%m%d).log"

# ---- 等待摄像头设备就绪 ----
# RK3566 上的 USB 摄像头或 MIPI CSI 摄像头可能需要几秒初始化
MAX_WAIT=30
WAITED=0
while [ ! -e /dev/video9 ] && [ $WAITED -lt $MAX_WAIT ]; do
    echo "[$(date)] 等待摄像头 /dev/video9 ... (${WAITED}s)"
    sleep 1
    WAITED=$((WAITED + 1))
done

if [ ! -e /dev/video9 ]; then
    echo "[$(date)] 警告: /dev/video9 未就绪，尝试继续启动..."
fi

# ---- 进入项目目录 ----
cd "${PROJECT_DIR}" || {
    echo "[$(date)] 错误: 无法进入目录 ${PROJECT_DIR}"
    exit 1
}

# ---- 启动视觉识别 ----
echo "[$(date)] ========== 视觉识别系统启动 =========="
echo "[$(date)] 脚本: ${SCRIPT_NAME}"
echo "[$(date)] 目录: ${PROJECT_DIR}"
echo "[$(date)] 日志: ${LOG_FILE}"

# 如果有显示器，设置 DISPLAY
export DISPLAY="${DISPLAY:-:0}"

# 运行 Python 脚本，输出重定向到日志
exec "${PYTHON}" "${SCRIPT_NAME}" >> "${LOG_FILE}" 2>&1
