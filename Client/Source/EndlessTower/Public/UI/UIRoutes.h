#pragma once

#include "CoreMinimal.h"

/** 界面路由键（FName 字符串在 .cpp 里定义，避免静态初始化顺序问题） */
namespace UIRoutes
{
    extern const FName MainMenu;
    extern const FName HUD;
    extern const FName Toast;
    extern const FName Loading;
}

/** 界面显示时的输入模式 */
enum class EUIInputMode : uint8
{
    /** 只响应 UI，鼠标可见（主菜单、设置） */
    UIOnly,
    /** 游戏与 UI 同时响应（HUD 需要拖拽/点击时） */
    GameAndUI,
    /** 只响应游戏输入，鼠标隐藏（纯战斗） */
    GameOnly
};
