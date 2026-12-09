// 包含应用程序类头文件，定义Application类接口
#include "application.h"
// 包含板级支持头文件，提供硬件抽象层接口（如获取显示屏、LED等）
#include "board.h"
// 包含显示屏操作头文件，用于控制设备显示屏
#include "display.h"
// 包含系统信息工具类头文件，提供系统信息（如MAC地址、内存使用）
#include "system_info.h"
// 包含ML307模块SSL传输头文件，处理ML307模块的SSL网络通信
#include "ml307_ssl_transport.h"
// 包含音频编解码器头文件，用于音频数据的编解码（如Opus）
#include "audio_codec.h"
// 包含MQTT协议头文件，实现MQTT通信协议
#include "mqtt_protocol.h"
// 包含WebSocket协议头文件，实现WebSocket通信协议
#include "websocket_protocol.h"
// 包含Font Awesome图标头文件，提供图标常量（如下载图标）
#include "font_awesome_symbols.h"
// 包含物联网设备管理器头文件，管理物联网设备状态和指令
#include "iot/thing_manager.h"
// 包含WiFi站模式头文件，用于退出时断开WiFi
#include "wifi_station.h"

// 包含C字符串操作库，提供字符串处理函数（如strcmp、memcpy）
#include <cstring>
// 包含ESP32日志库，用于日志输出（如ESP_LOGI、ESP_LOGE）
#include <esp_log.h>
// 包含cJSON库，用于JSON数据解析和生成
#include <cJSON.h>
// 包含GPIO驱动头文件，用于GPIO引脚操作（未直接使用，可能为依赖项）
#include <driver/gpio.h>
// 包含网络地址转换库，提供网络字节序转换函数（如ntohs）
#include <arpa/inet.h>

// 定义日志标签，用于标识当前模块日志输出（此处为"Application"）
#define TAG "Application"

// 声明外部二进制数据：错误注册提示音频（P3格式）的起始地址（由链接器生成）
extern const char p3_err_reg_start[] asm("_binary_err_reg_p3_start");
// 声明外部二进制数据：错误注册提示音频的结束地址
extern const char p3_err_reg_end[] asm("_binary_err_reg_p3_end");
// 声明外部二进制数据：SIM卡错误提示音频的起始地址
extern const char p3_err_pin_start[] asm("_binary_err_pin_p3_start");
// 声明外部二进制数据：SIM卡错误提示音频的结束地址
extern const char p3_err_pin_end[] asm("_binary_err_pin_p3_end");
// 声明外部二进制数据：WiFi配置提示音频的起始地址
extern const char p3_wificonfig_start[] asm("_binary_wificonfig_p3_start");
// 声明外部二进制数据：WiFi配置提示音频的结束地址
extern const char p3_wificonfig_end[] asm("_binary_wificonfig_p3_end");
// 声明外部二进制数据：固件升级提示音频的起始地址
extern const char p3_upgrade_start[] asm("_binary_upgrade_p3_start");
// 声明外部二进制数据：固件升级提示音频的结束地址
extern const char p3_upgrade_end[] asm("_binary_upgrade_p3_end");

// 定义设备状态字符串数组，将枚举状态映射为可读字符串（用于日志和显示）
static const char *const STATE_STRINGS[] = {
    "unknown",      // 未知状态
    "starting",     // 启动中
    "configuring",  // 配置中
    "idle",         // 空闲
    "connecting",   // 连接中
    "listening",    // 聆听中
    "speaking",     // 说话中
    "upgrading",    // 升级中
    "fatal_error",  // 致命错误
    "invalid_state" // 无效状态
};

// Application类构造函数：初始化应用程序核心资源
Application::Application()
{
    // 创建FreeRTOS事件组，用于多任务事件同步（如音频输入/输出就绪事件）
    event_group_ = xEventGroupCreate();
    // 创建后台任务实例，分配8*4096字节栈空间（用于异步任务处理）
    background_task_ = new BackgroundTask(4096 * 8);

    // 设置OTA版本检查URL（从配置宏获取）
    ota_.SetCheckVersionUrl(CONFIG_OTA_VERSION_URL);
    // 设置OTA请求头：设备ID（使用MAC地址作为唯一标识）
    ota_.SetHeader("Device-Id", SystemInfo::GetMacAddress().c_str());
}

// Application类析构函数：释放应用程序资源
Application::~Application()
{
    // 如果后台任务存在，释放其内存
    if (background_task_ != nullptr)
    {
        delete background_task_;
    }
    // 删除FreeRTOS事件组，释放系统资源
    vEventGroupDelete(event_group_);
}

// 检查固件新版本：周期性查询OTA服务器，处理升级逻辑
/**void Application::CheckNewVersion()
{
    // 获取板级单例实例（用于硬件访问）
    auto &board = Board::GetInstance();
    // 获取显示屏实例（用于显示升级状态）
    auto display = board.GetDisplay();
    // 设置OTA请求的POST数据（包含设备信息JSON）
    ota_.SetPostData(board.GetJson());

    // 无限循环：持续检查新版本（失败后重试）
    while (true)
    {
        // 调用OTA模块检查版本，返回检查是否成功
        bool success = ota_.CheckVersion();
        // 如果OTA服务器返回激活码，显示激活码
        if (ota_.HasActivationCode())
        {
            DisplayActivationCode();
        }
        // 如果版本检查成功
        if (success)
        {
            // 如果检测到新版本
            if (ota_.HasNewVersion())
            //if(0)
            {
                // 显示升级提示（标题"Info"，消息"正在升级固件"）
                Alert("Info", "正在升级固件");
                // 等待设备状态变为空闲（确保升级前无其他任务）
                do
                {
                    // 每3秒检查一次状态
                    vTaskDelay(pdMS_TO_TICKS(3000));
                } while (GetDeviceState() != kDeviceStateIdle);

                // 使用主任务调度升级（不可取消）
                Schedule([this, &board, display]()
                         {
                    // 设置设备状态为"升级中"
                    SetDeviceState(kDeviceStateUpgrading);
                    
                    // 显示屏显示下载图标和新版本号
                    display->SetIcon(FONT_AWESOME_DOWNLOAD);
                    display->SetStatus("新版本 " + ota_.GetFirmwareVersion());

                    // 禁用省电模式（确保升级过程稳定供电）
                    board.SetPowerSaveMode(false);
#if CONFIG_USE_AUDIO_PROCESSING
                    // 停止唤醒词检测（避免升级中误触发）
                    wake_word_detect_.StopDetection();
#endif
                    // 预先关闭音频输入输出（避免升级中音频操作干扰）
                    auto codec = board.GetAudioCodec();
                    codec->EnableInput(false);
                    codec->EnableOutput(false);
                    {
                        // 加锁清空音频解码队列（防止残留数据）
                        std::lock_guard<std::mutex> lock(mutex_);
                        audio_decode_queue_.clear();
                    }
                    // 等待所有后台任务完成
                    background_task_->WaitForCompletion();
                    // 释放后台任务资源
                    delete background_task_;
                    background_task_ = nullptr;
                    // 延迟1秒，确保资源释放完成
                    vTaskDelay(pdMS_TO_TICKS(1000));

                    // 开始固件升级，注册进度回调（显示进度和速度）
                    //ota_.StartUpgrade([display](int progress, size_t speed) {
                        // 格式化进度字符串（如"50% 2KB/s"）
                        //char buffer[64];
                        //snprintf(buffer, sizeof(buffer), "%d%% %zuKB/s", progress, speed / 1024);
                        // 显示屏更新升级进度
                        //display->SetStatus(buffer);
                    //});

                    // 如果升级成功，设备会重启（不会执行到此处）
                    // 升级失败：显示错误信息并重启
                    //display->SetStatus("更新失败");
                    //ESP_LOGI(TAG, "Firmware upgrade failed...");
                    //vTaskDelay(pdMS_TO_TICKS(3000));
                    //esp_restart(); });
            }
            else
            {
                // 无新版本：标记当前版本为有效，并显示当前版本号
                ota_.MarkCurrentVersionValid();
                display->ShowNotification("版本 " + ota_.GetCurrentVersion());
            }
            // 退出检查循环（单次检查完成）
            return;
        }

        // 检查失败：60秒后重试
        vTaskDelay(pdMS_TO_TICKS(60000));
    }
}*/

// 显示激活码：在显示屏上展示OTA返回的激活码和消息
void Application::DisplayActivationCode()
{
    // 日志输出激活消息和激活码
    ESP_LOGI(TAG, "Activation Message: %s", ota_.GetActivationMessage().c_str());
    ESP_LOGI(TAG, "Activation Code: %s", ota_.GetActivationCode().c_str());
    // 获取显示屏实例，显示激活消息（持续30秒）
    auto display = Board::GetInstance().GetDisplay();
    display->ShowNotification(ota_.GetActivationMessage(), 30000);
}

// 告警提示：显示消息并播放对应本地音频
void Application::Alert(const std::string &title, const std::string &message)
{
    // 日志输出告警标题和消息
    ESP_LOGW(TAG, "Alert: %s, %s", title.c_str(), message.c_str());
    // 获取显示屏实例，显示告警消息
    auto display = Board::GetInstance().GetDisplay();
    display->ShowNotification(message);

    // 根据消息内容播放对应本地音频
    if (message == "进入配网模式")
    {
        // 播放WiFi配置提示音频（使用二进制数据p3_wificonfig_*）
        PlayLocalFile(p3_wificonfig_start, p3_wificonfig_end - p3_wificonfig_start);
    }
    else if (message == "正在升级固件")
    {
        // 播放升级提示音频（使用二进制数据p3_upgrade_*）
        PlayLocalFile(p3_upgrade_start, p3_upgrade_end - p3_upgrade_start);
    }
    else if (message == "请插入SIM卡")
    {
        // 播放SIM卡错误提示音频（使用二进制数据p3_err_pin_*）
        PlayLocalFile(p3_err_pin_start, p3_err_pin_end - p3_err_pin_start);
    }
    else if (message == "无法接入网络，请检查流量卡状态")
    {
        // 播放网络注册失败提示音频（使用二进制数据p3_err_reg_*）
        PlayLocalFile(p3_err_reg_start, p3_err_reg_end - p3_err_reg_start);
    }
}

// 播放本地音频文件：解析二进制音频数据并加入解码队列
void Application::PlayLocalFile(const char *data, size_t size)
{
    // 日志输出音频文件大小
    ESP_LOGI(TAG, "PlayLocalFile: %zu bytes", size);
    // 设置解码采样率为16000Hz（本地音频固定采样率）
    SetDecodeSampleRate(16000);
    // 遍历二进制数据，解析每个音频帧（BinaryProtocol3格式）
    for (const char *p = data; p < data + size;)
    {
        // 将当前指针转换为BinaryProtocol3结构体（音频帧头）
        auto p3 = (BinaryProtocol3 *)p;
        // 指针移动到帧头之后（跳过帧头）
        p += sizeof(BinaryProtocol3);

        // 解析 payload_size（网络字节序转主机字节序）
        auto payload_size = ntohs(p3->payload_size);
        // 分配opus数据缓冲区
        std::vector<uint8_t> opus;
        opus.resize(payload_size);
        // 复制payload数据到opus缓冲区
        memcpy(opus.data(), p3->payload, payload_size);
        // 指针移动到下一个帧头
        p += payload_size;

        // 加锁将opus数据加入音频解码队列（供输出线程处理）
        std::lock_guard<std::mutex> lock(mutex_);
        audio_decode_queue_.emplace_back(std::move(opus));
    }
}

// 切换聊天状态：根据当前状态切换（空闲→聆听，聆听→空闲，说话中→中止）
void Application::ToggleChatState()
{
    // 使用主任务调度状态切换（确保线程安全）
    Schedule([this]()
             {
        // 如果协议未初始化，输出错误日志并返回
        if (!protocol_) {
            ESP_LOGE(TAG, "Protocol not initialized");
            return;
        }

        // 如果当前状态为空闲
        if (device_state_ == kDeviceStateIdle) {
            // 设置状态为"连接中"
            SetDeviceState(kDeviceStateConnecting);
            // 打开音频通道
            if (!protocol_->OpenAudioChannel()) {
                // 打开失败，显示错误并恢复空闲状态
                Alert("Error", "Failed to open audio channel");
                SetDeviceState(kDeviceStateIdle);
                return;
            }

            // 启用持续聆听模式
            keep_listening_ = true;
            // 发送开始聆听指令（自动停止模式）
            protocol_->SendStartListening(kListeningModeAutoStop);
            // 设置状态为"聆听中"
            SetDeviceState(kDeviceStateListening);
        } else if (device_state_ == kDeviceStateSpeaking) {
            // 如果当前状态为说话中，中止说话
            AbortSpeaking(kAbortReasonNone);
        } else if (device_state_ == kDeviceStateListening) {
            // 如果当前状态为聆听中，关闭音频通道
            protocol_->CloseAudioChannel();
        } });
}

// 开始聆听：手动触发聆听状态（非唤醒词触发）
void Application::StartListening()
{
    // 使用主任务调度（线程安全）
    Schedule([this]()
             {
        // 协议未初始化则返回
        if (!protocol_) {
            ESP_LOGE(TAG, "Protocol not initialized");
            return;
        }
        
        // 禁用持续聆听（手动模式需显式停止）
        keep_listening_ = false;
        // 如果当前状态为空闲
        if (device_state_ == kDeviceStateIdle) {
            // 如果音频通道未打开
            if (!protocol_->IsAudioChannelOpened()) {
                // 设置状态为"连接中"
                SetDeviceState(kDeviceStateConnecting);
                // 打开音频通道
                if (!protocol_->OpenAudioChannel()) {
                    // 打开失败，恢复空闲状态并显示错误
                    SetDeviceState(kDeviceStateIdle);
                    Alert("Error", "Failed to open audio channel");
                    return;
                }
            }
            // 发送开始聆听指令（手动停止模式）
            protocol_->SendStartListening(kListeningModeManualStop);
            // 设置状态为"聆听中"
            SetDeviceState(kDeviceStateListening);
        } else if (device_state_ == kDeviceStateSpeaking) {
            // 如果当前状态为说话中，中止说话
            AbortSpeaking(kAbortReasonNone);
            // 发送开始聆听指令（手动停止模式）
            protocol_->SendStartListening(kListeningModeManualStop);
            // 延迟120ms等待音频缓冲区清空（FIXME：临时解决缓冲区残留问题）
            vTaskDelay(pdMS_TO_TICKS(120));
            // 设置状态为"聆听中"
            SetDeviceState(kDeviceStateListening);
        } });
}

// 停止聆听：手动停止聆听状态
void Application::StopListening()
{
    // 使用主任务调度（线程安全）
    Schedule([this]()
             {
        // 如果当前状态为聆听中
        if (device_state_ == kDeviceStateListening) {
            // 发送停止聆听指令
            protocol_->SendStopListening();
            // 恢复空闲状态
            SetDeviceState(kDeviceStateIdle);
        } });
}

// 应用程序启动：初始化硬件、网络、协议和任务
void Application::Start()
{
    // 获取板级单例实例
    auto &board = Board::GetInstance();
    // 设置初始状态为"启动中"
    SetDeviceState(kDeviceStateStarting);

    /* 初始化显示屏 */
    auto display = board.GetDisplay();

    /* 初始化音频编解码器 */
    auto codec = board.GetAudioCodec();
    // 设置解码采样率为编解码器输出采样率
    opus_decode_sample_rate_ = codec->output_sample_rate();
    // 创建Opus解码器实例（指定采样率和声道数）
    opus_decoder_ = std::make_unique<OpusDecoderWrapper>(opus_decode_sample_rate_, 1);
    // 创建Opus编码器实例（16000Hz采样率，单声道，指定帧时长）
    opus_encoder_ = std::make_unique<OpusEncoderWrapper>(16000, 1, OPUS_FRAME_DURATION_MS);
    // 根据板型设置Opus编码器复杂度（ML307用5节省带宽，WiFi板用3节省CPU）
    if (board.GetBoardType() == "ml307")
    {
        ESP_LOGI(TAG, "ML307 board detected, setting opus encoder complexity to 5");
        opus_encoder_->SetComplexity(5);
    }
    else
    {
        ESP_LOGI(TAG, "WiFi board detected, setting opus encoder complexity to 3");
        opus_encoder_->SetComplexity(3);
    }

    // 如果编解码器输入采样率不是16000Hz，配置重采样器（输入→16000Hz）
    if (codec->input_sample_rate() != 16000)
    {
        input_resampler_.Configure(codec->input_sample_rate(), 16000);
        reference_resampler_.Configure(codec->input_sample_rate(), 16000);
    }
    // 注册音频输入就绪回调（ISR上下文）
    codec->OnInputReady([this, codec]()
                        {
        // 标记高优先级任务是否被唤醒（初始化为未唤醒）
        BaseType_t higher_priority_task_woken = pdFALSE;
        // 从ISR中设置"AUDIO_INPUT_READY_EVENT"事件位
        xEventGroupSetBitsFromISR(event_group_, AUDIO_INPUT_READY_EVENT, &higher_priority_task_woken);
        // 返回是否需要触发任务切换
        return higher_priority_task_woken == pdTRUE; });
    // 注册音频输出就绪回调（ISR上下文）
    codec->OnOutputReady([this]()
                         {
        BaseType_t higher_priority_task_woken = pdFALSE;
        // 从ISR中设置"AUDIO_OUTPUT_READY_EVENT"事件位
        xEventGroupSetBitsFromISR(event_group_, AUDIO_OUTPUT_READY_EVENT, &higher_priority_task_woken);
        return higher_priority_task_woken == pdTRUE; });
    // 启动音频编解码器
    codec->Start();

    /* 创建主循环任务 */
    xTaskCreate([](void *arg)
                {
        // 将参数转换为Application实例指针
        Application* app = (Application*)arg;
        // 执行主循环
        app->MainLoop();
        // 任务结束后删除自身
        vTaskDelete(NULL); }, "main_loop", 4096 * 2, this, 2, &main_loop_task_); // 任务名"main_loop"，栈大小8KB，优先级2，保存句柄供Stop

    /* 启动网络（等待网络就绪） */
    board.StartNetwork();

    // 初始化通信协议（显示屏显示"初始化协议"）
    display->SetStatus("初始化协议");
#ifdef CONFIG_CONNECTION_TYPE_WEBSOCKET
    // 如果配置为WebSocket模式，创建WebSocket协议实例
    protocol_ = std::make_unique<WebsocketProtocol>();
#else
    // 否则创建MQTT协议实例
    protocol_ = std::make_unique<MqttProtocol>();
#endif
    // 注册网络错误回调（显示错误消息）
    protocol_->OnNetworkError([this](const std::string &message)
                              { Alert("Error", std::move(message)); });
    // 注册接收音频回调（将音频数据加入解码队列）
    protocol_->OnIncomingAudio([this](std::vector<uint8_t> &&data)
                               {
        // 加锁确保线程安全，仅在"说话中"状态处理音频
        std::lock_guard<std::mutex> lock(mutex_);
        if (device_state_ == kDeviceStateSpeaking) {
            audio_decode_queue_.emplace_back(std::move(data));
        } });
    // 注册音频通道打开回调
    protocol_->OnAudioChannelOpened([this, codec, &board]()
                                    {
        // 禁用省电模式（确保音频传输稳定）
        board.SetPowerSaveMode(false);
        // 如果服务器采样率与设备输出采样率不一致，输出警告
        if (protocol_->server_sample_rate() != codec->output_sample_rate()) {
            ESP_LOGW(TAG, "服务器的音频采样率 %d 与设备输出的采样率 %d 不一致，重采样后可能会失真",
                protocol_->server_sample_rate(), codec->output_sample_rate());
        }
        // 设置解码采样率为服务器采样率
        SetDecodeSampleRate(protocol_->server_sample_rate());
        // 清空物联网状态缓存（准备发送最新状态）
        last_iot_states_.clear();
        // 获取物联网设备管理器实例，发送设备描述符JSON
        auto& thing_manager = iot::ThingManager::GetInstance();
        protocol_->SendIotDescriptors(thing_manager.GetDescriptorsJson()); });
    // 注册音频通道关闭回调
    protocol_->OnAudioChannelClosed([this, &board]()
                                    {
        // 启用省电模式（降低功耗）
        board.SetPowerSaveMode(true);
        // 调度主任务清理（清空聊天消息，恢复空闲状态）
        Schedule([this]() {
            auto display = Board::GetInstance().GetDisplay();
            display->SetChatMessage("", "");
            SetDeviceState(kDeviceStateIdle);
        }); });
    // 注册接收JSON消息回调（解析并处理不同类型消息）
    protocol_->OnIncomingJson([this, display](const cJSON *root)
                              {
        // 解析消息类型字段
        auto type = cJSON_GetObjectItem(root, "type");
        if (strcmp(type->valuestring, "tts") == 0) {  // TTS（文本转语音）消息
            auto state = cJSON_GetObjectItem(root, "state");
            if (strcmp(state->valuestring, "start") == 0) {  // TTS开始
                Schedule([this]() {
                    // 清除中止标志，状态切换为"说话中"
                    aborted_ = false;
                    if (device_state_ == kDeviceStateIdle || device_state_ == kDeviceStateListening) {
                        SetDeviceState(kDeviceStateSpeaking);
                    }
                });
            } else if (strcmp(state->valuestring, "stop") == 0) {  // TTS结束
                Schedule([this]() {
                    // 如果当前为"说话中"状态
                    if (device_state_ == kDeviceStateSpeaking) {
                        // 等待后台任务完成
                        background_task_->WaitForCompletion();
                        // 如果启用持续聆听，切换回"聆听中"；否则恢复空闲
                        if (keep_listening_) {
                            protocol_->SendStartListening(kListeningModeAutoStop);
                            SetDeviceState(kDeviceStateListening);
                        } else {
                            SetDeviceState(kDeviceStateIdle);
                        }
                    }
                });
            } else if (strcmp(state->valuestring, "sentence_start") == 0) {  // 句子开始
                // 解析文本内容并显示
                auto text = cJSON_GetObjectItem(root, "text");
                if (text != NULL) {
                    ESP_LOGI(TAG, "<< %s", text->valuestring);
                    Schedule([this, display, message = std::string(text->valuestring)]() {
                        display->SetChatMessage("assistant", message);
                    });
                }
            }
        } else if (strcmp(type->valuestring, "stt") == 0) {  // STT（语音转文本）消息
            // 解析文本内容并显示
            auto text = cJSON_GetObjectItem(root, "text");
            if (text != NULL) {
                ESP_LOGI(TAG, ">> %s", text->valuestring);
                Schedule([this, display, message = std::string(text->valuestring)]() {
                    display->SetChatMessage("user", message);
                });
            }
        } else if (strcmp(type->valuestring, "llm") == 0) {  // LLM（大语言模型）消息
            // 解析情感字段并显示
            auto emotion = cJSON_GetObjectItem(root, "emotion");
            if (emotion != NULL) {
                Schedule([this, display, emotion_str = std::string(emotion->valuestring)]() {
                    display->SetEmotion(emotion_str);
                });
            }
        } else if (strcmp(type->valuestring, "iot") == 0) {  // 物联网指令消息
            // 解析指令数组并调用物联网管理器执行
            auto commands = cJSON_GetObjectItem(root, "commands");
            if (commands != NULL) {
                auto& thing_manager = iot::ThingManager::GetInstance();
                for (int i = 0; i < cJSON_GetArraySize(commands); ++i) {
                    auto command = cJSON_GetArrayItem(commands, i);
                    thing_manager.Invoke(command);
                }
            }
        } });
#if 1
    // 创建OTA版本检查任务（周期性检查新版本）
    xTaskCreate([](void *arg)
                {
        Application* app = (Application*)arg;
        app->CheckNewVersion();
        vTaskDelete(NULL); }, "check_new_version", 4096 * 2, this, 1, nullptr); // 任务名"check_new_version"，栈8KB，优先级1
#endif
#if CONFIG_USE_AUDIO_PROCESSING // 如果启用音频处理
    // 初始化音频处理器（指定输入声道数和参考声道）
    audio_processor_.Initialize(codec->input_channels(), codec->input_reference());
    // 注册音频处理器输出回调（编码并发送音频）
    audio_processor_.OnOutput([this](std::vector<int16_t> &&data)
                              {
        // 使用后台任务编码音频（避免阻塞主线程）
        background_task_->Schedule([this, data = std::move(data)]() mutable {
            opus_encoder_->Encode(std::move(data), [this](std::vector<uint8_t>&& opus) {
                // 调度主任务发送音频数据
                Schedule([this, opus = std::move(opus)]() {
                    protocol_->SendAudio(opus);
                });
            });
        }); });

    // 初始化唤醒词检测器（指定输入声道数和参考声道）
    wake_word_detect_.Initialize(codec->input_channels(), codec->input_reference());
    // 注册VAD（语音活动检测）状态变化回调
    wake_word_detect_.OnVadStateChange([this](bool speaking)
                                       {
        // 调度主任务更新语音检测状态和LED
        Schedule([this, speaking]() {
            if (device_state_ == kDeviceStateListening) {
                // 更新语音检测标志
                if (speaking) {
                    voice_detected_ = true;
                } else {
                    voice_detected_ = false;
                }
                // 更新LED状态
                auto led = Board::GetInstance().GetLed();
                led->OnStateChanged();
            }
        }); });

    // 注册唤醒词检测回调
    wake_word_detect_.OnWakeWordDetected([this](const std::string &wake_word)
                                         {
        // 调度主任务处理唤醒事件
        Schedule([this, &wake_word]() {
            // 如果当前状态为空闲
            if (device_state_ == kDeviceStateIdle) {
                // 设置状态为"连接中"
                SetDeviceState(kDeviceStateConnecting);
                // 编码唤醒词数据（用于服务器验证）
                wake_word_detect_.EncodeWakeWordData();

                // 打开音频通道
                if (!protocol_->OpenAudioChannel()) {
                    ESP_LOGE(TAG, "Failed to open audio channel");
                    // 打开失败，恢复空闲状态并重启检测
                    SetDeviceState(kDeviceStateIdle);
                    wake_word_detect_.StartDetection();
                    return;
                }
                
                // 发送唤醒词编码数据
                std::vector<uint8_t> opus;
                while (wake_word_detect_.GetWakeWordOpus(opus)) {
                    protocol_->SendAudio(opus);
                }
                // 发送唤醒词检测通知
                protocol_->SendWakeWordDetected(wake_word);
                ESP_LOGI(TAG, "Wake word detected: %s", wake_word.c_str());
                // 启用持续聆听
                keep_listening_ = true;
                // 设置状态为"聆听中"
                SetDeviceState(kDeviceStateListening);
            } else if (device_state_ == kDeviceStateSpeaking) {
                // 如果正在说话，中止当前说话
                AbortSpeaking(kAbortReasonWakeWordDetected);
            }

            // 重启唤醒词检测
            wake_word_detect_.StartDetection();
        }); });
    // 启动唤醒词检测
    wake_word_detect_.StartDetection();
#endif

    // 设置初始状态为"空闲"
    SetDeviceState(kDeviceStateIdle);
}

// 调度任务：将任务加入主任务队列并触发事件
void Application::Schedule(std::function<void()> callback)
{
    {
        // 加锁将任务加入主任务列表
        std::lock_guard<std::mutex> lock(mutex_);
        main_tasks_.push_back(std::move(callback));
    }
    // 设置"SCHEDULE_EVENT"事件位，唤醒主循环处理任务
    xEventGroupSetBits(event_group_, SCHEDULE_EVENT);
}

// 主循环：处理事件（音频输入/输出就绪、调度任务）
// The Main Loop controls the chat state and websocket connection
// If other tasks need to access the websocket or chat state,
// they should use Schedule to call this function
void Application::MainLoop()
{
    // 无限循环等待事件
    while (true)
    {
        // 等待事件组中的任一事件（调度任务、音频输入就绪、音频输出就绪）
        auto bits = xEventGroupWaitBits(event_group_,
                                        SCHEDULE_EVENT | AUDIO_INPUT_READY_EVENT | AUDIO_OUTPUT_READY_EVENT,
                                        pdTRUE, pdFALSE, portMAX_DELAY); // 清除事件位，等待任意事件，阻塞等待

        // 如果音频输入就绪
        if (bits & AUDIO_INPUT_READY_EVENT)
        {
            InputAudio(); // 处理音频输入
        }
        // 如果音频输出就绪
        if (bits & AUDIO_OUTPUT_READY_EVENT)
        {
            OutputAudio(); // 处理音频输出
        }
        // 如果有调度任务
        if (bits & SCHEDULE_EVENT)
        {
            // 加锁获取任务列表（转移所有权避免长时间持有锁）
            std::unique_lock<std::mutex> lock(mutex_);
            std::list<std::function<void()>> tasks = std::move(main_tasks_);
            lock.unlock();
            // 依次执行所有任务
            for (auto &task : tasks)
            {
                task();
            }
        }
    }
}

// 重置解码器：清空队列并重置解码器状态
void Application::ResetDecoder()
{
    // 加锁确保线程安全
    std::lock_guard<std::mutex> lock(mutex_);
    // 重置Opus解码器状态（避免前一帧影响）
    opus_decoder_->ResetState();
    // 清空音频解码队列
    audio_decode_queue_.clear();
    // 更新最后输出时间（用于静音检测）
    last_output_time_ = std::chrono::steady_clock::now();
}

// 输出音频：从解码队列取数据解码并输出到编解码器
void Application::OutputAudio()
{
    // 获取当前时间（用于静音检测）
    auto now = std::chrono::steady_clock::now();
    // 获取音频编解码器实例
    auto codec = Board::GetInstance().GetAudioCodec();
    // 最大静音时间（10秒无音频则关闭输出）
    const int max_silence_seconds = 10;

    // 加锁检查解码队列
    std::unique_lock<std::mutex> lock(mutex_);
    if (audio_decode_queue_.empty())
    {
        // 队列为空且状态为空闲
        if (device_state_ == kDeviceStateIdle)
        {
            // 计算静音时长
            auto duration = std::chrono::duration_cast<std::chrono::seconds>(now - last_output_time_).count();
            // 如果超过最大静音时间，关闭音频输出
            if (duration > max_silence_seconds)
            {
                codec->EnableOutput(false);
            }
        }
        return;
    }

    // 如果当前状态为聆听中，清空队列（不输出音频）
    if (device_state_ == kDeviceStateListening)
    {
        audio_decode_queue_.clear();
        return;
    }

    // 更新最后输出时间
    last_output_time_ = now;
    // 取出队列首元素（移动语义避免拷贝）
    auto opus = std::move(audio_decode_queue_.front());
    audio_decode_queue_.pop_front();
    lock.unlock(); // 解锁（后续解码在后台任务执行）

    // 使用后台任务解码音频（避免阻塞主线程）
    background_task_->Schedule([this, codec, opus = std::move(opus)]() mutable
                               {
        // 如果已中止，直接返回
        if (aborted_) {
            return;
        }

        // 解码Opus数据为PCM
        std::vector<int16_t> pcm;
        if (!opus_decoder_->Decode(std::move(opus), pcm)) {
            return;
        }

        // 如果采样率不一致，进行重采样
        if (opus_decode_sample_rate_ != codec->output_sample_rate()) {
            // 计算目标采样点数
            int target_size = output_resampler_.GetOutputSamples(pcm.size());
            std::vector<int16_t> resampled(target_size);
            // 执行重采样
            output_resampler_.Process(pcm.data(), pcm.size(), resampled.data());
            pcm = std::move(resampled);
        }
        
        // 输出PCM数据到编解码器
        codec->OutputData(pcm); });
}

// 输入音频：从编解码器获取音频数据并处理
void Application::InputAudio()
{
    // 获取音频编解码器实例
    auto codec = Board::GetInstance().GetAudioCodec();
    // 存储输入音频数据
    std::vector<int16_t> data;
    // 从编解码器读取音频数据（失败则返回）
    if (!codec->InputData(data))
    {
        return;
    }

    // 如果输入采样率不是16000Hz，进行重采样
    if (codec->input_sample_rate() != 16000)
    {
        // 如果是双声道输入（麦克风+参考声道）
        if (codec->input_channels() == 2)
        {
            // 分离麦克风声道和参考声道
            auto mic_channel = std::vector<int16_t>(data.size() / 2);
            auto reference_channel = std::vector<int16_t>(data.size() / 2);
            for (size_t i = 0, j = 0; i < mic_channel.size(); ++i, j += 2)
            {
                mic_channel[i] = data[j];
                reference_channel[i] = data[j + 1];
            }
            // 分别重采样麦克风和参考声道
            auto resampled_mic = std::vector<int16_t>(input_resampler_.GetOutputSamples(mic_channel.size()));
            auto resampled_reference = std::vector<int16_t>(reference_resampler_.GetOutputSamples(reference_channel.size()));
            input_resampler_.Process(mic_channel.data(), mic_channel.size(), resampled_mic.data());
            reference_resampler_.Process(reference_channel.data(), reference_channel.size(), resampled_reference.data());
            // 合并重采样后的双声道数据
            data.resize(resampled_mic.size() + resampled_reference.size());
            for (size_t i = 0, j = 0; i < resampled_mic.size(); ++i, j += 2)
            {
                data[j] = resampled_mic[i];
                data[j + 1] = resampled_reference[i];
            }
        }
        else
        {
            // 单声道重采样
            auto resampled = std::vector<int16_t>(input_resampler_.GetOutputSamples(data.size()));
            input_resampler_.Process(data.data(), data.size(), resampled.data());
            data = std::move(resampled);
        }
    }

#if CONFIG_USE_AUDIO_PROCESSING // 如果启用音频处理
    // 如果音频处理器运行中，输入数据进行处理（如降噪）
    if (audio_processor_.IsRunning())
    {
        audio_processor_.Input(data);
    }
    // 如果唤醒词检测运行中，输入数据进行检测
    if (wake_word_detect_.IsDetectionRunning())
    {
        wake_word_detect_.Feed(data);
    }
#else // 未启用音频处理
    // 仅在"聆听中"状态编码并发送音频
    if (device_state_ == kDeviceStateListening)
    {
        // 后台任务编码音频（避免阻塞主线程）
        background_task_->Schedule([this, data = std::move(data)]() mutable
                                   { opus_encoder_->Encode(std::move(data), [this](std::vector<uint8_t> &&opus)
                                                           {
                // 调度主任务发送音频
                Schedule([this, opus = std::move(opus)]() {
                    protocol_->SendAudio(opus);
                }); }); });
    }
#endif
}

// 中止说话：设置中止标志并通知服务器
void Application::AbortSpeaking(AbortReason reason)
{
    ESP_LOGI(TAG, "Abort speaking");
    // 设置中止标志（后台解码任务会检查此标志）
    aborted_ = true;
    // 通知服务器中止说话
    protocol_->SendAbortSpeaking(reason);
}

// 设置设备状态：更新状态并执行对应操作
void Application::SetDeviceState(DeviceState state)
{
    // 如果状态未变化，直接返回
    if (device_state_ == state)
    {
        return;
    }

    // 更新状态并输出日志
    device_state_ = state;
    ESP_LOGI(TAG, "STATE: %s", STATE_STRINGS[device_state_]);
    // 等待所有后台任务完成（状态切换前确保无残留任务）
    background_task_->WaitForCompletion();

    // 获取硬件实例
    auto &board = Board::GetInstance();
    auto codec = board.GetAudioCodec();
    auto display = board.GetDisplay();
    auto led = board.GetLed();
    // 更新LED状态
    led->OnStateChanged();
    // 根据新状态执行操作
    switch (state)
    {
    case kDeviceStateUnknown: // 未知状态
    case kDeviceStateIdle:    // 空闲状态
        // 显示"待命"，情感设为中性
        display->SetStatus("待命");
        display->SetEmotion("neutral");
#ifdef CONFIG_USE_AUDIO_PROCESSING
        // 停止音频处理
        audio_processor_.Stop();
#endif
        break;
    case kDeviceStateConnecting:         // 连接中
        display->SetStatus("连接中..."); // 显示连接状态
        break;
    case kDeviceStateListening: // 聆听中
        // 显示"聆听中"，情感中性
        display->SetStatus("聆听中...");
        display->SetEmotion("neutral");
        // 重置解码器和编码器状态
        ResetDecoder();
        opus_encoder_->ResetState();
#if CONFIG_USE_AUDIO_PROCESSING
        // 启动音频处理
        audio_processor_.Start();
#endif
        // 更新物联网设备状态
        UpdateIotStates();
        break;
    case kDeviceStateSpeaking: // 说话中
        // 显示"说话中"
        display->SetStatus("说话中...");
        // 重置解码器
        ResetDecoder();
        // 启用音频输出
        codec->EnableOutput(true);
#if CONFIG_USE_AUDIO_PROCESSING
        // 停止音频处理（避免回声）
        audio_processor_.Stop();
#endif
        break;
    default: // 其他状态不处理
        break;
    }
}

// 设置解码采样率：更新解码器和重采样器配置
void Application::SetDecodeSampleRate(int sample_rate)
{
    // 如果采样率未变化，直接返回
    if (opus_decode_sample_rate_ == sample_rate)
    {
        return;
    }

    // 更新解码采样率
    opus_decode_sample_rate_ = sample_rate;
    // 重新创建解码器（使用新采样率）
    opus_decoder_.reset();
    opus_decoder_ = std::make_unique<OpusDecoderWrapper>(opus_decode_sample_rate_, 1);

    // 获取编解码器实例
    auto codec = Board::GetInstance().GetAudioCodec();
    // 如果采样率不一致，配置输出重采样器
    if (opus_decode_sample_rate_ != codec->output_sample_rate())
    {
        ESP_LOGI(TAG, "Resampling audio from %d to %d", opus_decode_sample_rate_, codec->output_sample_rate());
        output_resampler_.Configure(opus_decode_sample_rate_, codec->output_sample_rate());
    }
}

// 更新物联网状态：获取设备状态并发送变更
void Application::UpdateIotStates()
{
    // 获取物联网设备管理器实例
    auto &thing_manager = iot::ThingManager::GetInstance();
    // 获取当前设备状态JSON
    auto states = thing_manager.GetStatesJson();
    // 如果状态有变化，发送更新
    if (states != last_iot_states_)
    {
        last_iot_states_ = states;
        protocol_->SendIotStates(states);
    }
}

/* ==================== 停止小智AI聊天(供退出回原工程菜单) ==================== */
void Application::Stop()
{
    // 停止唤醒词检测与音频处理
#if CONFIG_USE_AUDIO_PROCESSING
    wake_word_detect_.StopDetection();
    audio_processor_.Stop();
#endif
    auto& board = Board::GetInstance();
    // 关闭音频输入输出
    auto codec = board.GetAudioCodec();
    if (codec) {
        codec->EnableInput(false);
        codec->EnableOutput(false);
    }
    // 断开并释放通信协议
    if (protocol_) {
        protocol_->CloseAudioChannel();
        protocol_.reset();
    }
    // 断开WiFi
    WifiStation::GetInstance().Stop();
    // 删除主循环任务
    if (main_loop_task_) {
        vTaskDelete(main_loop_task_);
        main_loop_task_ = nullptr;
    }
    // 释放Opus编解码器(便于可重入时重新创建)
    opus_encoder_.reset();
    opus_decoder_.reset();
    // 停止并释放小智的显示+SPI2/LCD+音频 (让出硬件, 供原工程spi_init+spilcd_init恢复)
    board.Stop();
    device_state_ = kDeviceStateUnknown;
    ESP_LOGI(TAG, "Application stopped, hardware released to original project");
}

/* ==================== 融合接口: 供原工程(main.c, C语言)调用 ==================== */
extern "C" {
#include "esp_event.h"
#include "nvs_flash.h"

// 启动小智AI聊天(创建默认事件循环+NVS初始化+Application主逻辑)
// 返回后小智的主循环任务已在后台运行, 由小智的LVGL接管LCD显示
void ai_chat_start(void)
{
    esp_err_t err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
        ESP_LOGE("ai_chat", "event_loop_create_default err=%d", err);
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        nvs_flash_erase();
        ret = nvs_flash_init();
    }
    if (ret != ESP_OK)
        ESP_LOGE("ai_chat", "nvs_flash_init err=%d", ret);
    Application::GetInstance().Start();
}

// 停止小智AI聊天(由main.c在退出时调用, 让小智释放所有硬件资源, 之后原工程恢复LCD)
void ai_chat_stop(void)
{
    Application::GetInstance().Stop();
}
}