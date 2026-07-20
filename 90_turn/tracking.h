#ifndef TRACKING_H
#define TRACKING_H

#include <stdint.h>


/*
调试时建议：
中心附近仍摇摆：降低 LINE_KP_MIN。
偏离后回线太慢：提高 LINE_KP_MAX或减小 LINE_GAIN_TRANSITION_ERROR。
缓慢蛇形、容易越过中心：提高 LINE_KD_MM_PER_ERROR。
车头转动惯性明显：提高 LINE_YAW_DAMPING_MM_PER_DEG。
出现快速细碎抖动：降低 LINE_KD或提高 LINE_D_FILTER_ALPHA。
*/

/*
 * tracking.h 参数说明
 *
 * 电机与速度变量的对应关系：
 *   motor 1 / speed_1：右轮
 *   motor 2 / speed_2：左轮
 *
 * 除 empty.syscfg 中的硬件定时器周期外，循迹、速度PI、转弯和显示相关的
 * 可调参数都集中在本文件。修改参数后需要重新编译并烧录程序。
 */

/* ==================== 任务周期 ==================== */

/*
 * 灰度扫描和状态机的执行周期，单位ms。
 * 必须与 empty.syscfg 中 PIT.timerPeriod 保持一致，目前两者均为10ms。
 */
#define TRACKING_STATE_PERIOD_MS       10U

/*
 * 每经过多少个10ms周期执行一次编码器测速和速度PI。
 * 当前为5，因此速度环周期为 10ms × 5 = 50ms。
 */
#define SPEED_CONTROL_DIVIDER           5U

/*
 * 速度环周期，单位s，由上面两个参数自动计算。
 * 用于编码器速度换算、Yaw差分和目标速度斜坡，不建议单独修改此表达式。
 */
#define SPEED_CONTROL_PERIOD_S         \
    (0.001f * TRACKING_STATE_PERIOD_MS * SPEED_CONTROL_DIVIDER)

/* ==================== 编码器与车轮 ==================== */

/*
 * 编码器每圈的有效计数值。
 * 需要按照实际编码器线数、减速比和当前中断计数方式填写。
 * 数值偏大会使计算速度偏小，数值偏小会使计算速度偏大。
 */
#define ENCODER_LINES                 260.0f

/* 驱动轮直径，单位mm；用于把编码器圈数换算为小车行驶距离。 */
#define WHEEL_DIAMETER_MM             67.0f

/* 圆周率，仅用于计算车轮周长，一般不需要调整。 */
#define TRACKING_PI                    3.1415926f

/* ==================== 左右轮共用的速度PI ==================== */

/*
 * 小车直行时的左右轮基础目标速度，单位mm/s。
 * 转弯时左右轮分别使用“基础速度 + 差速”和“基础速度 - 差速”，
 * 因此左右轮平均目标速度仍保持为该值。
 */
#define SPEED_TARGET_MM_S             200.0f

/* 单轮允许的最小目标速度，单位mm/s；当前不允许速度目标为负，即不反转。 */
#define SPEED_TARGET_MIN_MM_S           0.0f

/*
 * 单轮允许的最大目标速度，单位mm/s。
 * 应不小于 SPEED_TARGET_MM_S + TURN_DIFF_MAX_MM_S，否则最大转弯差速会被截断。
 */
#define SPEED_TARGET_MAX_MM_S         400.0f

/*
 * 速度PI比例系数。增大后轮速响应更快，但过大会造成抖动或速度振荡。
 * 左右轮直行和转弯都使用这一组Kp/Ki。
 */
#define SPEED_KP                        0.5f

/*
 * 速度PI积分系数。增大后消除稳态误差更快，但过大会造成超调和积分振荡。
 * 当前积分量按每个50ms控制周期累加，因此改变速度环周期后通常需要重新整定Ki。
 */
#define SPEED_KI                        0.4f

/*
 * PI积分绝对值上限，用来防止积分项无限累积。
 * 若车辆长时间达不到目标速度仍出现较大积分，可适当减小该值。
 */
#define SPEED_PI_INTEGRAL_LIMIT     10000.0f

/* PI允许输出的最小PWM。当前为0，表示控制器可以让电机停止输出。 */
#define SPEED_PWM_MIN                    0.0f

/*
 * PI允许输出的最大PWM，必须与PWM定时器周期相匹配。
 * motor.c中的最终PWM安全限幅也使用该值。
 */
#define SPEED_PWM_MAX                 4000.0f

/* ==================== 目标速度斜坡 ==================== */

/*
 * 目标轮速上升斜率，单位mm/s²。
 * 当前50ms周期下，每次最多增加 800 × 0.05 = 40mm/s。
 * 增大后加速和入弯更快，减小后速度变化更平滑。
 */
#define SPEED_RAMP_ACCEL_MM_S2        1200.0f

/*
 * 目标轮速下降斜率，单位mm/s²。
 * 当前50ms周期下，每次最多减少40mm/s。
 * 若转弯末段角度过冲，可适当增大该值，让差速更快降下来。
 */
#define SPEED_RAMP_DECEL_MM_S2        1200.0f

/* ==================== 灰度循迹 ==================== */

/*
 * 8路灰度传感器从通道0到通道7的循迹权重。
 * 左侧通道使用正权重、右侧通道使用负权重；离中心越远，绝对值越大。
 * 这组权重保持连续递增，避免中心附近无响应、到外侧突然大幅修正。
 */
#define FOLLOWLINE_WEIGHT_VALUES      {100, 55, 35, 8, -8, -35, -55, -100}

/*
 * CD4051切换通道后等待信号稳定的CPU周期数。
 * 太小可能导致灰度值不稳定，太大会增加10ms控制中断的执行时间。
 */
#define GRAY_CHANNEL_SETTLE_CYCLES    3200U

/*
 * 灰度位置误差的绝对值上限。应与最外侧权重的绝对值一致，
 * 防止异常组合产生超出控制器设计范围的误差。
 */
#define LINE_ERROR_MAX                100.0f

/*
 * 平滑非线性P增益的最小值和最大值，单位(mm/s)/误差值。
 * 中心附近使用LINE_KP_MIN抑制摇摆，偏差较大时平滑接近LINE_KP_MAX以快速回线。
 */
#define LINE_KP_MIN                     0.10f
#define LINE_KP_MAX                     0.50f

/*
 * 非线性P增益从小增益过渡到大增益的误差尺度。
 * 数值越小越早使用大增益，回线更快；数值越大则中心附近更柔和。
 */
#define LINE_GAIN_TRANSITION_ERROR     35.0f

/*
 * 循迹D系数。D项根据10ms内灰度位置误差的变化速度提前加强或撤销修正，
 * 用来减少越过中心后的反向摆动。过大会放大数字灰度跳变产生的噪声。
 */
#define LINE_KD_MM_PER_ERROR            0.12f

/*
 * 循迹误差变化率的一阶低通系数，范围0~1。
 * 越接近1越平稳但D项响应更慢，越接近0响应更快但更容易抖动。
 */
#define LINE_D_FILTER_ALPHA             0.90f

/*
 * 普通直线循迹使用的Yaw_g阻尼系数，与直角转弯阻尼相互独立。
 * 车身已经向某方向转动时，该阻尼会减小同方向循迹差速，抑制蛇形摇摆。
 */
#define LINE_YAW_DAMPING_MM_PER_DEG     0.30f

/*
 * 直线循迹中左转对应的Yaw_g方向。左转时Yaw_g为正则设+1，为负则设-1。
 * 该参数只影响普通循迹，不改变直角转弯的TURN_YAW_SIGN。
 */
#define LINE_YAW_SIGN                   1.0f

/*
 * 普通循迹允许输出的最大左右轮速度偏置，单位mm/s。
 * 最终目标为右轮“基础速度+偏置”、左轮“基础速度-偏置”。
 */
#define LINE_DIFF_MAX_MM_S             60.0f

/* ==================== 左直角转弯 ==================== */

/*
 * 左侧4路灰度传感器中，至少有多少路检测到黑线才判定为左直角。
 * 减小会更灵敏但容易误触发，增大能抑制误触发但可能漏检。
 */
#define LEFT_TURN_THRESHOLD             3

/*
 * 检测到左直角后继续直行的时间，单位ms。
 * 用于让车体转动中心进入路口；过大会冲过转弯点，过小会提前转弯。
 */
#define TURN_ENTRY_FORWARD_MS         580U

/*
 * 每次完成直角转弯后，暂时关闭下一次直角检测的时间，单位ms。
 * 在此期间灰度循迹、目标速度斜坡和速度PI仍正常运行，只忽略新的直角触发，
 * 用于让小车驶离路口并重新回到黑线上。数值越大，恢复直角检测越晚；设为0关闭锁定。
 */
#define TURN_DETECTION_LOCKOUT_MS     4000U

/* 左直角的目标Yaw变化量，单位°。 */
#define TURN_TARGET_ANGLE_DEG          83.0f

/*
 * 转弯结束角度容差，单位°。
 * 当前剩余角度不大于3°时退出转弯状态，即约在87°开始恢复直行目标。
 * 最终机械惯性和Yaw_g阻尼会继续影响实际停止角度。
 */
#define TURN_EXIT_TOLERANCE_DEG         15.0f

/*
 * 左转时Yaw和Yaw_g的方向符号。
 * 若实车左转时Yaw增大，保持+1；若左转时Yaw减小，改为-1。
 */
#define TURN_YAW_SIGN                   1.0f

/*
 * 剩余角度比例系数，单位(mm/s)/°。
 * 角度比例产生的差速 = 该系数 × 剩余角度。
 * 增大后转弯更强、更快，但过大会增加角度过冲。
 */
#define TURN_ANGLE_KP_MM_S_PER_DEG      3.0f

/*
 * Yaw角速度阻尼系数，单位约为mm/°。
 * 阻尼差速 = 该系数 × Yaw_g；小车转得越快，控制器减掉的差速越多。
 * 若90°过冲可适当增大，若转弯明显乏力或提前变直可适当减小。
 */
#define TURN_YAW_DAMPING_MM_PER_DEG     0.70f

/*
 * 转弯期间允许的最小差速，单位mm/s。
 * 当前为0，使角度控制和Yaw_g阻尼能够把差速平滑降到0。
 * 若实车在接近目标角时因机械死区而转不动，可提高到20～35mm/s。
 */
#define TURN_DIFF_MIN_MM_S              0.0f

/*
 * 转弯期间允许的最大差速，单位mm/s。
 * 当前最大目标为右轮780mm/s、左轮20mm/s，平均速度仍为400mm/s。
 * 增大后转弯半径更小，但不能使单轮目标超过速度上下限。
 */
#define TURN_DIFF_MAX_MM_S            180.0f

/* ==================== Yaw角速度滤波 ==================== */

/*
 * Yaw_g一阶低通滤波系数，范围应为0～1。
 * 越接近1，显示和阻尼越平稳但延迟越大；越接近0，响应越快但噪声越明显。
 * Yaw_g由相邻两个50ms周期的Yaw差分得到，单位为°/s。
 */
#define YAW_RATE_FILTER_ALPHA           0.80f

/* ==================== 启动、按键与OLED ==================== */

/* 上电后等待陀螺仪数据稳定的时间，单位ms。 */
#define STARTUP_DELAY_MS             2000U

/* KEY1按键消抖时间，单位ms。 */
#define KEY_DEBOUNCE_MS                20U

/* OLED主循环刷新间隔，单位ms；不会改变10ms/50ms控制周期。 */
#define OLED_REFRESH_DELAY_MS          50U

/*
 * OLED速度显示的单位换算除数。
 * 编码器速度内部单位为mm/s，除以1000后显示为m/s。
 */
#define OLED_SPEED_UNIT_MM_S          1000.0f

/*
 * delay_ms中1ms对应的CPU周期数。
 * 当前CPU为80MHz，因此使用80000；更改系统主频后需要同步修改。
 */
#define DELAY_CYCLES_PER_MS          80000U

/* ==================== 对外状态与接口 ==================== */

extern volatile int motor_enable;             /* 1：允许运行；0：停止电机 */
extern int turning;                            /* 1：正在执行直角转弯 */
extern volatile float speed_1, speed_2;       /* 右轮、左轮实测速度，mm/s */
extern float speed_set_diff_L;                 /* 左轮当前PI输出PWM */
extern float speed_set_diff_R;                 /* 右轮当前PI输出PWM */

void tracking_update_10ms(void);               /* 灰度扫描、状态机和角度外环 */
void tracking_speed_control_50ms(void);        /* 测速、目标斜坡和双轮速度PI */
void tracking_reset_pid(void);                 /* 启动前复位状态、积分和速度给定 */

#endif
