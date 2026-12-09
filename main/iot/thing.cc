// 包含Thing类的头文件
#include "thing.h"
// 包含Application类的头文件
#include "application.h"

// 包含ESP32日志功能头文件
#include <esp_log.h>

// 定义Thing类的日志标签
#define TAG "Thing"


// 开始iot命名空间
namespace iot {

// 静态全局变量：存储设备类型与创建函数的映射表（键为设备类型字符串，值为创建函数）
static std::map<std::string, std::function<Thing*()>>* thing_creators = nullptr;

// 设备注册函数：将设备类型与对应的创建函数注册到映射表
void RegisterThing(const std::string& type, std::function<Thing*()> creator) {
    // 若映射表未初始化，则创建新的映射表实例
    if (thing_creators == nullptr) {
        thing_creators = new std::map<std::string, std::function<Thing*()>>();
    }
    // 将设备类型与创建函数添加到映射表
    (*thing_creators)[type] = creator;
}

// 设备创建函数：根据设备类型从映射表中查找并调用创建函数，返回设备实例
Thing* CreateThing(const std::string& type) {
    // 在映射表中查找指定类型的设备创建函数
    auto creator = thing_creators->find(type);
    // 若未找到对应类型的创建函数，输出错误日志并返回空指针
    if (creator == thing_creators->end()) {
        ESP_LOGE(TAG, "Thing type not found: %s", type.c_str());
        return nullptr;
    }
    // 调用创建函数，返回新创建的设备实例
    return creator->second();
}

// Thing类方法：生成设备描述信息的JSON字符串（包含名称、描述、属性和方法）
std::string Thing::GetDescriptorJson() {
    // 初始化JSON字符串
    std::string json_str = "{";
    // 添加设备名称字段
    json_str += "\"name\":\"" + name_ + "\",";
    // 添加设备描述字段
    json_str += "\"description\":\"" + description_ + "\",";
    // 添加属性描述（调用Properties的GetDescriptorJson方法）
    json_str += "\"properties\":" + properties_.GetDescriptorJson() + ",";
    // 添加方法描述（调用Methods的GetDescriptorJson方法）
    json_str += "\"methods\":" + methods_.GetDescriptorJson();
    // 闭合JSON对象
    json_str += "}";
    // 返回构建完成的JSON字符串
    return json_str;
}

// Thing类方法：生成设备状态信息的JSON字符串（包含名称和属性状态）
std::string Thing::GetStateJson() {
    // 初始化JSON字符串
    std::string json_str = "{";
    // 添加设备名称字段
    json_str += "\"name\":\"" + name_ + "\",";
    // 添加属性状态（调用Properties的GetStateJson方法）
    json_str += "\"state\":" + properties_.GetStateJson();
    // 闭合JSON对象
    json_str += "}";
    // 返回构建完成的JSON字符串
    return json_str;
}

// Thing类方法：处理外部命令调用，解析参数并执行对应方法
void Thing::Invoke(const cJSON* command) {
    // 从JSON命令中解析出"method"字段（方法名）
    auto method_name = cJSON_GetObjectItem(command, "method");
    // 从JSON命令中解析出"parameters"字段（输入参数）
    auto input_params = cJSON_GetObjectItem(command, "parameters");

    // 尝试执行方法调用逻辑
    try {
        // 根据方法名从方法列表中获取目标方法
        auto& method = methods_[method_name->valuestring];
        // 遍历方法的所有参数，解析并设置输入值
        for (auto& param : method.parameters()) {
            // 从输入参数中查找当前参数名对应的JSON项
            auto input_param = cJSON_GetObjectItem(input_params, param.name().c_str());
            // 若参数为必填项且未提供，抛出异常
            if (param.required() && input_param == nullptr) {
                throw std::runtime_error("Parameter " + param.name() + " is required");
            }
            // 根据参数类型设置值（数值型）
            if (param.type() == kValueTypeNumber) {
                param.set_number(input_param->valueint);
            } 
            // 根据参数类型设置值（字符串型）
            else if (param.type() == kValueTypeString) {
                param.set_string(input_param->valuestring);
            } 
            // 根据参数类型设置值（布尔型）
            else if (param.type() == kValueTypeBoolean) {
                param.set_boolean(input_param->valueint == 1);
            }
        }

        // 将方法调用任务调度到应用主线程执行（避免在中断或非主线程中执行耗时操作）
        Application::GetInstance().Schedule([&method]() {
            method.Invoke();
        });
    } 
    // 捕获运行时异常（如方法未找到）
    catch (const std::runtime_error& e) {
        // 输出方法未找到的错误日志
        ESP_LOGE(TAG, "Method not found: %s", method_name->valuestring);
        // 退出方法调用流程
        return;
    }
}


// 结束iot命名空间
} // namespace iot