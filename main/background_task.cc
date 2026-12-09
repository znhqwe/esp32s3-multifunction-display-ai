// 包含后台任务类头文件，引入BackgroundTask类的声明
#include "background_task.h"

// 包含ESP32日志库头文件，用于日志输出（如ESP_LOGI、ESP_LOGW）
#include <esp_log.h>

// 定义日志标签，标识当前模块（此处为"BackgroundTask"），用于日志输出前缀
#define TAG "BackgroundTask"

// 后台任务类构造函数：创建后台任务并初始化
// 参数：stack_size - 任务栈大小（字节）
BackgroundTask::BackgroundTask(uint32_t stack_size) {
    // 创建FreeRTOS任务：任务入口为lambda函数，接收BackgroundTask实例指针作为参数
    xTaskCreate([](void* arg) {
        // 将void*参数转换为BackgroundTask指针
        BackgroundTask* task = (BackgroundTask*)arg;
        // 调用后台任务主循环函数
        task->BackgroundTaskLoop();
    }, "background_task",  // 任务名称
    stack_size,            // 任务栈大小（由构造函数参数传入）
    this,                  // 传递给任务入口函数的参数（当前BackgroundTask实例）
    1,                     // 任务优先级（1级，低于主线程）
    &background_task_handle_);  // 任务句柄（用于后续管理任务）
}

// 后台任务类析构函数：清理后台任务资源
BackgroundTask::~BackgroundTask() {
    // 如果任务句柄有效（任务已创建）
    if (background_task_handle_ != nullptr) {
        // 删除FreeRTOS任务（停止后台任务）
        vTaskDelete(background_task_handle_);
    }
}

// 调度任务：将回调函数加入任务队列，由后台线程执行
// 参数：callback - 待执行的任务回调函数
void BackgroundTask::Schedule(std::function<void()> callback) {
    // 加锁保护任务队列和活动任务计数（确保线程安全）
    std::lock_guard<std::mutex> lock(mutex_);
    // 如果活动任务数达到30（阈值），输出警告日志（防止任务积压）
    if (active_tasks_ >= 30) {
        ESP_LOGW(TAG, "active_tasks_ == %u", active_tasks_.load());
    }
    // 增加活动任务计数（原子操作，多线程安全）
    active_tasks_++;
    // 向任务队列添加包装后的任务：执行回调后更新活动任务计数并通知完成
    main_tasks_.emplace_back([this, cb = std::move(callback)]() {
        // 执行用户传入的回调函数
        cb();
        {
            // 加锁更新活动任务计数和通知条件变量
            std::lock_guard<std::mutex> lock(mutex_);
            // 减少活动任务计数（原子操作）
            active_tasks_--;
            // 如果任务队列为空且活动任务数为0，通知等待的线程（如WaitForCompletion）
            if (main_tasks_.empty() && active_tasks_ == 0) {
                condition_variable_.notify_all();
            }
        }
    });
    // 通知后台任务循环有新任务到来（唤醒等待的条件变量）
    condition_variable_.notify_all();
}

// 等待任务完成：阻塞当前线程，直到所有后台任务执行完毕
void BackgroundTask::WaitForCompletion() {
    // 加锁并等待条件变量：任务队列为空且活动任务数为0
    std::unique_lock<std::mutex> lock(mutex_);
    condition_variable_.wait(lock, [this]() {
        // 等待条件：任务队列已清空且所有任务执行完成
        return main_tasks_.empty() && active_tasks_ == 0;
    });
}

// 后台任务主循环：持续从队列中获取并执行任务
void BackgroundTask::BackgroundTaskLoop() {
    // 输出任务启动日志
    ESP_LOGI(TAG, "background_task started");
    // 无限循环：持续处理任务队列
    while (true) {
        // 加锁并等待条件变量：任务队列不为空（有新任务）
        std::unique_lock<std::mutex> lock(mutex_);
        condition_variable_.wait(lock, [this]() { return !main_tasks_.empty(); });
        
        // 将任务队列中的所有任务转移到局部列表（减少锁持有时间）
        std::list<std::function<void()>> tasks = std::move(main_tasks_);
        // 解锁：允许其他线程继续添加任务
        lock.unlock();

        // 依次执行所有获取到的任务
        for (auto& task : tasks) {
            task();
        }
    }
}