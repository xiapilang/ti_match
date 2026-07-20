#include "tracking.h"
#include "jy61p.h"
#include "motor.h"
#include "gray.h"

/* 编码器计数在 motor.c 的 GPIO 中断中累加。 */
extern volatile uint32_t counter_1_A, counter_2_A;

enum { STATE_STRAIGHT, STATE_TURN_STRAIGHT, STATE_TURN_ROTATE };

static uint8_t ctrl_state = STATE_STRAIGHT;
static uint16_t turn_entry_elapsed_ms = 0;
static uint32_t turn_detection_lockout_ms = 0;
static float turn_start_yaw = 0.0f;

/* 10ms 状态层产生期望轮速。 */
static float desired_speed_1 = SPEED_TARGET_MM_S;
static float desired_speed_2 = SPEED_TARGET_MM_S;

/* 50ms 速度层斜坡后的实际 PI 给定。 */
static float command_speed_1 = 0.0f;
static float command_speed_2 = 0.0f;

/* 两个车轮共用同一组 Kp/Ki，但分别保存积分状态。 */
static float integral_1 = 0.0f;
static float integral_2 = 0.0f;

/* 普通循迹PD的历史状态；离开直线状态后重新初始化，防止回线时产生D冲击。 */
static float line_last_error = 0.0f;
static float line_derivative_filtered = 0.0f;
static uint8_t line_pd_initialized = 0;

volatile int motor_enable = 0;
int turning = 0;
volatile float speed_1 = 0.0f;
volatile float speed_2 = 0.0f;
float speed_set_diff_L = 0.0f;
float speed_set_diff_R = 0.0f;

static const int weight[8] = FOLLOWLINE_WEIGHT_VALUES;

static float clamp_float(float value, float minimum, float maximum)
{
    if (value < minimum) return minimum;
    if (value > maximum) return maximum;
    return value;
}

static void set_desired_speed(float motor_1, float motor_2)
{
    desired_speed_1 = clamp_float(
        motor_1, SPEED_TARGET_MIN_MM_S, SPEED_TARGET_MAX_MM_S);
    desired_speed_2 = clamp_float(
        motor_2, SPEED_TARGET_MIN_MM_S, SPEED_TARGET_MAX_MM_S);
}

/* 根据50ms控制周期限制目标轮速变化率。 */
static float ramp_speed(float current, float target)
{
    float step;

    if (target > current)
    {
        step = SPEED_RAMP_ACCEL_MM_S2 * SPEED_CONTROL_PERIOD_S;
        if (target - current > step) return current + step;
    }
    else
    {
        step = SPEED_RAMP_DECEL_MM_S2 * SPEED_CONTROL_PERIOD_S;
        if (current - target > step) return current - step;
    }

    return target;
}

/* 小误差使用低增益，大误差平滑过渡到高增益。 */
static float line_nonlinear_gain(float error)
{
    float error_square = error * error;
    float transition_square =
        LINE_GAIN_TRANSITION_ERROR * LINE_GAIN_TRANSITION_ERROR;
    float ratio = error_square / (error_square + transition_square);

    return LINE_KP_MIN + (LINE_KP_MAX - LINE_KP_MIN) * ratio;
}

/* 平滑非线性P + 误差D + 独立Yaw_g阻尼，输出左右轮速度偏置。 */
static float line_steering_pd(float error)
{
    float derivative_raw;
    float proportional;
    float derivative;
    float yaw_damping;
    float steering;

    if (!line_pd_initialized)
    {
        line_last_error = error;
        line_derivative_filtered = 0.0f;
        line_pd_initialized = 1;
    }

    derivative_raw =
        (error - line_last_error) / (0.001f * TRACKING_STATE_PERIOD_MS);
    line_last_error = error;

    line_derivative_filtered =
        LINE_D_FILTER_ALPHA * line_derivative_filtered +
        (1.0f - LINE_D_FILTER_ALPHA) * derivative_raw;

    proportional = line_nonlinear_gain(error) * error;
    derivative = LINE_KD_MM_PER_ERROR * line_derivative_filtered;
    yaw_damping =
        LINE_YAW_DAMPING_MM_PER_DEG * Yaw_g * LINE_YAW_SIGN;
    steering = proportional + derivative - yaw_damping;

    return clamp_float(steering, -LINE_DIFF_MAX_MM_S, LINE_DIFF_MAX_MM_S);
}

/* ========== 编码器测速（固定50ms） ========== */
static void calculate_speed(void)
{
    uint32_t count_1;
    uint32_t count_2;
    float distance_per_pulse;

    /* GPIO编码器中断优先级更高，快照和清零必须是原子操作。 */
    __disable_irq();
    count_1 = counter_1_A;
    count_2 = counter_2_A;
    counter_1_A = 0;
    counter_2_A = 0;
    __enable_irq();

    distance_per_pulse = TRACKING_PI * WHEEL_DIAMETER_MM / ENCODER_LINES;
    speed_1 = (float)count_1 * distance_per_pulse / SPEED_CONTROL_PERIOD_S;
    speed_2 = (float)count_2 * distance_per_pulse / SPEED_CONTROL_PERIOD_S;
}

/* 单轮PI，带积分限幅和输出饱和时的抗积分累积。 */
static float speed_pi_update(float target, float measured, float *integral)
{
    float error = target - measured;
    float integral_candidate = clamp_float(
        *integral + error,
        -SPEED_PI_INTEGRAL_LIMIT,
        SPEED_PI_INTEGRAL_LIMIT);
    float output_candidate =
        SPEED_KP * error + SPEED_KI * integral_candidate;

    if (output_candidate > SPEED_PWM_MAX)
    {
        if (error < 0.0f) *integral = integral_candidate;
        return SPEED_PWM_MAX;
    }

    if (output_candidate < SPEED_PWM_MIN)
    {
        if (error > 0.0f) *integral = integral_candidate;
        return SPEED_PWM_MIN;
    }

    *integral = integral_candidate;
    return output_candidate;
}

/* 左右轮在直行和转弯状态下始终调用这一套PI。 */
static void motor_speed_pi(float target_1, float target_2)
{
    float output_1 = speed_pi_update(target_1, speed_1, &integral_1);
    float output_2 = speed_pi_update(target_2, speed_2, &integral_2);

    motor_set_duty(1, (uint32_t)output_1);
    motor_set_duty(2, (uint32_t)output_2);

    /* motor 1为右轮，motor 2为左轮。 */
    speed_set_diff_R = output_1;
    speed_set_diff_L = output_2;
}

void tracking_reset_pid(void)
{
    ctrl_state = STATE_STRAIGHT;
    turn_entry_elapsed_ms = 0;
    turn_detection_lockout_ms = 0;
    turn_start_yaw = Yaw;
    turning = 0;

    integral_1 = 0.0f;
    integral_2 = 0.0f;
    line_last_error = 0.0f;
    line_derivative_filtered = 0.0f;
    line_pd_initialized = 0;
    command_speed_1 = 0.0f;
    command_speed_2 = 0.0f;
    set_desired_speed(SPEED_TARGET_MM_S, SPEED_TARGET_MM_S);
}

/* ========== 灰度扫描 + 状态与角度外环（固定10ms） ========== */
void tracking_update_10ms(void)
{
    int i;
    int weight_sum = 0;
    int black = 0;
    int left_total;
    float line_error;

    if (!motor_enable) return;

    /* 锁定期间仍正常循迹，只暂停新的直角触发。 */
    if (turn_detection_lockout_ms > 0)
    {
        if (turn_detection_lockout_ms <= TRACKING_STATE_PERIOD_MS)
            turn_detection_lockout_ms = 0;
        else
            turn_detection_lockout_ms -= TRACKING_STATE_PERIOD_MS;
    }

    gray_scan();
    for (i = 0; i < 8; i++)
    {
        if (gray_value[i])
        {
            weight_sum += weight[i];
            black++;
        }
    }

    if (black == 0) line_error = 0.0f;
    else            line_error = (float)weight_sum / (float)black;

    line_error = clamp_float(line_error, -LINE_ERROR_MAX, LINE_ERROR_MAX);

    left_total = gray_value[0] + gray_value[1] +
                 gray_value[2] + gray_value[3];

    if (ctrl_state == STATE_STRAIGHT)
    {
        float adjustment = line_steering_pd(line_error);
        set_desired_speed(
            SPEED_TARGET_MM_S + adjustment,
            SPEED_TARGET_MM_S - adjustment);

        if (turn_detection_lockout_ms == 0 &&
            left_total >= LEFT_TURN_THRESHOLD)
        {
            ctrl_state = STATE_TURN_STRAIGHT;
            turn_entry_elapsed_ms = 0;
        }
    }
    else if (ctrl_state == STATE_TURN_STRAIGHT)
    {
        line_pd_initialized = 0;
        set_desired_speed(SPEED_TARGET_MM_S, SPEED_TARGET_MM_S);

        turn_entry_elapsed_ms += TRACKING_STATE_PERIOD_MS;
        if (turn_entry_elapsed_ms >= TURN_ENTRY_FORWARD_MS)
        {
            ctrl_state = STATE_TURN_ROTATE;
            turn_start_yaw = Yaw;
            turning = 1;
        }
    }
    else /* STATE_TURN_ROTATE */
    {
        line_pd_initialized = 0;
        float turned = (Yaw - turn_start_yaw) * TURN_YAW_SIGN;
        float remaining = TURN_TARGET_ANGLE_DEG - turned;
        float yaw_rate = Yaw_g * TURN_YAW_SIGN;

        if (remaining <= TURN_EXIT_TOLERANCE_DEG)
        {
            ctrl_state = STATE_STRAIGHT;
            turning = 0;
            turn_detection_lockout_ms = TURN_DETECTION_LOCKOUT_MS;
            set_desired_speed(SPEED_TARGET_MM_S, SPEED_TARGET_MM_S);
        }
        else
        {
            float speed_diff =
                TURN_ANGLE_KP_MM_S_PER_DEG * remaining -
                TURN_YAW_DAMPING_MM_PER_DEG * yaw_rate;

            speed_diff = clamp_float(
                speed_diff, TURN_DIFF_MIN_MM_S, TURN_DIFF_MAX_MM_S);

            /* 保持左右轮平均目标速度为 SPEED_TARGET_MM_S。 */
            set_desired_speed(
                SPEED_TARGET_MM_S + speed_diff,
                SPEED_TARGET_MM_S - speed_diff);
        }
    }
}

/* ========== 目标斜坡 + 编码器测速 + 共用速度PI（固定50ms） ========== */
void tracking_speed_control_50ms(void)
{
    calculate_speed();

    if (!motor_enable)
    {
        command_speed_1 = 0.0f;
        command_speed_2 = 0.0f;
        integral_1 = 0.0f;
        integral_2 = 0.0f;
        speed_set_diff_L = 0.0f;
        speed_set_diff_R = 0.0f;
        motor_set_duty(1, 0);
        motor_set_duty(2, 0);
        return;
    }

    command_speed_1 = ramp_speed(command_speed_1, desired_speed_1);
    command_speed_2 = ramp_speed(command_speed_2, desired_speed_2);

    motor_speed_pi(command_speed_1, command_speed_2);
}
