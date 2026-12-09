// 防止头文件被重复包含的宏定义（开始）
#ifndef BACKGROUND_TASK_H
// 定义头文件包含保护宏，确保该头文件仅被编译一次
#define BACKGROUND_TASK_H

// 包含FreeRTOS核心头文件，提供FreeRTOS基础类型和宏定义
#include <freertos/FreeRTOS.h>
// 包含FreeRTOS任务管理头文件，提供任务创建、删除等API
#include <freertos/task.h>
// 包含C++标准互斥锁头文件，提供线程同步的互斥锁机制
#include <mutex>
// 包含C++标准列表容器头文件，用于存储待执行的任务队列
#include <list>
// 包含C++标准条件变量头文件，用于线程间的等待/通知机制
#include <condition_variable>
// 包含C++标准原子变量头文件，提供线程安全的原子操作
#include <atomic>

// 后台任务类：管理异步任务的调度和执行，避免阻塞主线程
class BackgroundTask {
public:
    // 构造函数：创建后台任务并初始化
    // 参数：stack_size - 任务栈大小（字节），默认8KB（4096*2）
    BackgroundTask(uint32_t stack_size = 4096 * 2);
    // 析构函数：停止并清理后台任务资源
    ~BackgroundTask();

    // 调度任务：将回调函数加入任务队列，由后台线程异步执行
    // 参数：callback - 待执行的任务回调函数
    void Schedule(std::function<void()> callback);
    // 等待任务完成：阻塞当前线程，直到所有后台任务执行完毕
    void WaitForCompletion();

private:
    // 互斥锁：保护任务队列和活动任务计数的线程安全访问
    std::mutex mutex_;
    // 任务队列：存储待执行的任务回调函数（std::function对象）
    std::list<std::function<void()>> main_tasks_;
    // 条件变量：用于通知后台线程有新任务或等待任务完成
    std::condition_variable condition_variable_;
    // FreeRTOS任务句柄：标识后台任务，用于任务管理（如删除任务）
    TaskHandle_t background_task_handle_ = nullptr;
    // 活动任务计数器：原子变量，线程安全地记录当前正在执行的任务数
    std::atomic<size_t> active_tasks_{0};

    // 后台任务主循环：持续从任务队列中获取并执行任务
    void BackgroundTaskLoop();
};

// 防止头文件被重复包含的宏定义（结束）
#endif