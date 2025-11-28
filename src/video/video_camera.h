#ifndef __VIDEO_CAMERA_H__
#define __VIDEO_CAMERA_H__

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
#define CAMERA_IMAGE_WIDTH 320
#define CAMERA_IMAGE_HEIGHT 240
/**
 * @brief 初始化摄像头视频系统
 * 
 * 该函数使用默认配置初始化摄像头硬件，并创建一个任务来处理视频帧的获取和处理。
 * 
 * @return 成功返回0，失败返回负值
 */
int video_camera_init(void);

/**
 * @brief 启动视频帧捕获
 * 
 * 该函数启动摄像头硬件开始捕获帧。
 * 应该在video_camera_init()之后调用。
 * 
 * @return 成功返回0，失败返回负值
 */
int video_camera_start(void);

/**
 * @brief 停止视频帧捕获
 * 
 * 该函数停止摄像头硬件的帧捕获。
 * 
 * @return 成功返回0，失败返回负值
 */
int video_camera_stop(void);

/**
 * @brief 从摄像头捕获单张照片
 * 
 * 该函数会自动执行：启动摄像头 -> 获取一帧 -> 释放缓冲区 -> 停止摄像头
 * 调用此函数前必须先初始化摄像头。
 * 
 * @param out_data 输出缓冲区指针（将指向摄像头缓冲区，使用后数据会失效）
 * @param out_size 输出数据大小（字节）
 * @param timeout_ms 超时时间（毫秒）
 * @return 成功返回0，失败返回-1
 * 
 * @warning 返回的数据指针在函数返回后立即失效，需要立即复制数据
 * @note 不需要调用video_camera_release_photo()，缓冲区会自动释放
 */
int video_camera_capture_photo(uint8_t **out_data, size_t *out_size, uint32_t timeout_ms);


#ifdef __cplusplus
}
#endif

#endif /* __VIDEO_CAMERA_H__ */