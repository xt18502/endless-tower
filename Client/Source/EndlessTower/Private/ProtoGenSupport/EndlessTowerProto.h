#pragma once

#include "Network/GatewayDefines.h"

#if ENDLESTOWER_WITH_PROTOBUF

/*
 * protobuf 33.x 的 pb 头会间接包含 absl / utf8_validity 等第三方头，
 * 其中 absl 的 `void verify() const;` 会撞上 UE 的 verify() 宏（C2062）。
 * 这里只在包含 pb 头的期间临时 undef verify，包含完立刻恢复，
 * 不影响本文件之后的 UE 代码。
 *
 * 所有业务代码请统一包含本包装头，不要直接 #include "ProtoGen/*.pb.h"。
 */

#pragma push_macro("verify")
#undef verify

#include "ProtoGen/anti_cheat.pb.h"
#include "ProtoGen/character_growth.pb.h"
#include "ProtoGen/combat.pb.h"
#include "ProtoGen/item.pb.h"
#include "ProtoGen/season.pb.h"
#include "ProtoGen/skill_resonance.pb.h"
#include "ProtoGen/skill_system.pb.h"
#include "ProtoGen/steam.pb.h"
#include "ProtoGen/tower_climb.pb.h"
#include "ProtoGen/trading.pb.h"

#pragma pop_macro("verify")

#endif // ENDLESTOWER_WITH_PROTOBUF
