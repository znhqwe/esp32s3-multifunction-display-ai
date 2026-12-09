// 防止头文件被重复包含的宏定义（开始）
#ifndef _APPLICATION_H_
// 定义头文件包含保护宏
#define _APPLICATION_H_

// 包含FreeRTOS核心头文件，提供任务管理和调度功能
#include <freertos/FreeRTOS.h>
// 包含FreeRTOS事件组头文件，用于多任务间事件同步
#include <freertos/event_groups.h>
// 包含FreeRTOS任务头文件，提供任务创建和删除等API
#include <freertos/task.h>

// 包含C++标准字符串头文件，提供std::string类
#include <string>
// 包含C++标准互斥锁头文件，提供线程同步机制
#include <mutex>
// 包含C++标准列表头文件，提供std::list容器
#include <list>

// 包含Opus编码器头文件，用于音频编码
#include <opus_encoder.h>
// 包含Opus解码器头文件，用于音频解码
#include <opus_decoder.h>
// 包含Opus重采样器头文件，用于音频采样率转换
#include <opus_resampler.h>

// 包含通信协议基类头文件，定义Protocol接口
#include "protocol.h"
// 包含OTA（固件升级）类头文件，提供固件升级功能
#include "ota.h"
// 包含后台任务类头文件，用于异步任务调度
#include "background_task.h"

// 如果启用音频处理功能（CONFIG_USE_AUDIO_PROCESSING宏定义）
#if CONFIG_USE_AUDIO_PROCESSING
// 包含唤醒词检测类头文件，用于检测唤醒词
#include "wake_word_detect.h"
// 包含音频处理器类头文件，用于音频数据处理（如降噪）
#include "audio_processor.h"
#endif

// 定义事件组位掩码：调度事件（用于触发主任务队列执行）
#define SCHEDULE_EVENT (1 << 0)
// 定义事件组位掩码：音频输入就绪事件（音频数据输入可用）
#define AUDIO_INPUT_READY_EVENT (1 << 1)
// 定义事件组位掩码：音频输出就绪事件（音频数据输出缓冲区可用）
#define AUDIO_OUTPUT_READY_EVENT (1 << 2)

// 设备状态枚举：定义设备可能的运行状态
enum DeviceState {
    kDeviceStateUnknown,          // 未知状态（初始状态）
    kDeviceStateStarting,         // 启动中（应用程序初始化阶段）
    kDeviceStateWifiConfiguring,  // WiFi配置中（用户配置网络阶段）
    kDeviceStateIdle,             // 空闲状态（就绪等待指令）
    kDeviceStateConnecting,       // 连接中（建立网络连接阶段）
    kDeviceStateListening,        // 聆听中（等待用户语音输入）
    kDeviceStateSpeaking,         // 说话中（播放音频响应）
    kDeviceStateUpgrading,        // 升级中（固件更新阶段）
    kDeviceStateFatalError        // 致命错误（需要重启恢复）
};

// 定义Opus音频编码的帧时长（毫秒），用于设置Opus编码器参数
#define OPUS_FRAME_DURATION_MS 60

// 应用程序主类：管理设备整体逻辑、状态和资源
class Application {
public:
    // 单例模式：获取Application唯一实例的静态方法
    static Application& GetInstance() {
        static Application instance;  // 静态局部变量，保证唯一实例
        return instance;
    }
    // 删除拷贝构造函数和赋值运算符，防止单例被复制
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    // 启动应用程序主逻辑（初始化硬件、网络、协议等）
    void Start();
    // 停止应用程序主逻辑（用于从AI聊天退出回原工程菜单）
    void Stop();
    // 获取当前设备状态（返回DeviceState枚举值）
    DeviceState GetDeviceState() const { return device_state_; }
    // 检查是否检测到语音活动（返回true表示检测到语音）
    bool IsVoiceDetected() const { return voice_detected_; }
    // 调度任务到主任务队列（线程安全，用于异步执行回调）
    void Schedule(std::function<void()> callback);
    // 设置设备状态（更新状态并触发状态相关操作）
    void SetDeviceState(DeviceState state);
    // 显示告警信息并播放对应提示音（参数：标题、消息内容）
    void Alert(const std::string& title, const std::string& message);
    // 中止当前说话状态（参数：中止原因，如唤醒词触发或手动中止）
    void AbortSpeaking(AbortReason reason);
    // 切换聊天状态（空闲→聆听，聆听→空闲，说话中→中止）
    void ToggleChatState();
    // 手动开始聆听（非唤醒词触发的聆听模式）
    void StartListening();
    // 手动停止聆听（结束当前聆听状态）
    void StopListening();
    // 更新物联网设备状态（获取并发送设备最新状态到服务器）
    void UpdateIotStates();

private:
    // 私有构造函数（单例模式，禁止外部实例化）
    Application();
    // 私有析构函数（单例模式，禁止外部销毁）
    ~Application();

#if CONFIG_USE_AUDIO_PROCESSING  // 如果启用音频处理功能
    WakeWordDetect wake_word_detect_;  // 唤醒词检测器实例（检测唤醒词触发）
    AudioProcessor audio_processor_;   // 音频处理器实例（处理输入音频，如降噪）
#endif
    Ota ota_;                          // OTA升级管理器实例（检查和执行固件升级）
    std::mutex mutex_;                 // 互斥锁（保护共享资源访问，如任务队列、音频队列）
    std::list<std::function<void()>> main_tasks_;  // 主任务队列（存储待执行的回调函数）
    std::unique_ptr<Protocol> protocol_;  // 通信协议智能指针（指向MQTT或WebSocket协议实例）
    EventGroupHandle_t event_group_;  // FreeRTOS事件组句柄（用于事件同步，如音频就绪、任务调度）
    volatile DeviceState device_state_ = kDeviceStateUnknown;  // 当前设备状态（volatile确保多线程可见性）
    bool keep_listening_ = false;     // 是否持续聆听标志（true表示TTS结束后继续聆听）
    bool aborted_ = false;            // 说话中止标志（true表示当前说话被中止）
    bool voice_detected_ = false;     // 语音检测标志（true表示检测到用户语音活动）
    std::string last_iot_states_;     // 上次发送的物联网状态JSON（用于检测状态变化）

    // 音频编解码相关成员
    BackgroundTask* background_task_ = nullptr;  // 后台任务实例（处理耗时操作如音频编解码）
    TaskHandle_t main_loop_task_ = nullptr;      // 主循环任务句柄（供Stop时删除）
    std::chrono::steady_clock::time_point last_output_time_;  // 上次音频输出时间（用于静音检测）
    std::list<std::vector<uint8_t>> audio_decode_queue_;  // 音频解码队列（存储待解码的Opus数据）

    std::unique_ptr<OpusEncoderWrapper> opus_encoder_;  // Opus编码器智能指针（编码音频为Opus格式）
    std::unique_ptr<OpusDecoderWrapper> opus_decoder_;  // Opus解码器智能指针（解码Opus数据为PCM）

    int opus_decode_sample_rate_ = -1;  // Opus解码采样率（动态调整，初始值-1表示未设置）
    OpusResampler input_resampler_;     // 输入音频重采样器（将麦克风输入采样率转为16000Hz）
    OpusResampler reference_resampler_; // 参考声道重采样器（用于降噪的参考声道采样率转换）
    OpusResampler output_resampler_;    // 输出音频重采样器（将解码PCM采样率转为设备输出采样率）

    // 主循环（处理事件、音频输入/输出、任务调度）
    void MainLoop();
    // 处理音频输入（从麦克风获取数据并处理）
    void InputAudio();
    // 处理音频输出（从解码队列取数据解码并播放）
    void OutputAudio();
    // 重置解码器状态（清空队列并重置Opus解码器）
    void ResetDecoder();
    // 设置解码采样率（更新解码器和重采样器配置）
    void SetDecodeSampleRate(int sample_rate);
    // 检查固件新版本（周期性查询OTA服务器）
    void CheckNewVersion();
    // 显示激活码（在显示屏上展示OTA返回的设备激活码）
    void DisplayActivationCode();

    // 播放本地音频文件（解析P3格式二进制音频数据并加入解码队列）
    void PlayLocalFile(const char* data, size_t size);
};

// 防止头文件被重复包含的宏定义（结束）
#endif // _APPLICATION_H_