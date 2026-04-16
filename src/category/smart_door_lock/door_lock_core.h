/**
 * @file door_lock_core.h
 * @brief 智能门锁核心调度模块
 *
 * 订阅门锁事件，根据事件类型启动对应的业务流程：
 * - FACE_DETECT:   开启 IR 摄像头 → 跑人脸+活体检测算法
 * - DISPLAY:       开启 RGB 摄像头 → 上屏
 * - CLOUD_STREAM:  开启 RGB 摄像头 → 推流到云端
 */

#ifndef __DOOR_LOCK_CORE_H__
#define __DOOR_LOCK_CORE_H__

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化门锁核心调度模块
 *
 * 订阅所有门锁事件，创建业务处理任务。
 * 需要在各管理模块（camera_mgr, algo_mgr, display_mgr, cloud_stream_mgr）
 * 的 ops 注册完成后调用。
 *
 * @return 0 成功，负值失败
 */
int door_lock_core_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __DOOR_LOCK_CORE_H__ */
