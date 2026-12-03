#pragma once
#include <stdint.h>

#include "logic/clock.h"

// D79 전원 단추를 2초 누르고, 소리가 나면 떼면 블루투스 짝을 지운다. 하드웨어를 모른다(컴퓨터에서 시험 가능).
//
//   까닭: 화면의 OK + ✕ 3초(짝 지우기)는 두 칸이 화면 오른쪽 같은 줄에 위아래로 있어, 써 보니 두 손가락을
//         함께 눌러도 기기가 받지 못할 때가 있었다. 기기가 다른 컴퓨터와 짝을 맺은 채 그 컴퓨터가 잠들어 있으면
//         이 컴퓨터에서는 아무 키도 나가지 않고, 짝을 바꿀 길이 막혔다.
//   규칙: 전원 칩(AXP2101)이 알려 주는 "길게 누름"을 받아, 손을 뗀 순간에 짝을 지운다(Ev::PairReset).
//         화면의 OK + ✕ 는 그대로 둔다.
//         (가) 길게 누름의 시간은 칩이 정한다: PekConfig::IRQ_MS(2초). 강제 끄기는 PekConfig::OFF_MS(6초)다.
//              (M5Unified 는 1초 · 4초로 둔다.)
//         (나) 켠 뒤 BOOT_IGNORE_MS 안에 온 길게 누름은 받지 않는다: 꺼진 기기를 켜려고 단추를 길게 누른 손이 짝을
//              지우면 안 된다. 칩은 켜는 누름도 2초를 넘기면 길게 누름으로 적는다.
//         (다) 길게 누름을 받으면 소리로 알리고, 손을 떼기를 기다린다. 길게 누름에서 RELEASE_MAX_MS 안에 떼면 지운다.
//              그보다 늦게 떼면 끄려던 손으로 보고 지우지 않는다. 뗌이 끝내 오지 않으면(칩이 전원을 끊었다) 아무 일도 없다.
//         (라) 뗌은 이렇게 가린다: 칩에는 단추의 지금 상태를 읽는 비트가 없고, 누름 · 뗌 신호(오름 · 내림)만 적힌다.
//              첫 신호가 오면 SETTLE_MS 동안 신호를 모은다. 한 방향만 왔으면 눌린 상태에서 한 번 바뀐 것이므로 뗌이다
//              (방향이 어느 쪽인지 몰라도 된다). 두 방향이 다 왔으면 접점이 떨린 것(뗌 + 다시 누름)으로 보고 지우지 않은 채
//              계속 기다린다(Codex 3차 검토). 떼면서 떨린 손은 그다음 신호가 없어 결국 지우지 않는다(다시 누르면 된다).
//              까닭: 기기를 끄려고 단추를 6초 누르는 손도 2초를 지난다. 2초에 곧바로 지우면 끌 때마다 짝이 사라진다
//              (Gemini 1차 검토). 시간만으로 늦춰 지우면 칩의 시계 오차(±10%)에 걸린다(Gemini · Codex 2차 검토).
//              뗀 순간을 보면 칩의 시계와 상관없이 "끄려던 손"과 "지우려던 손"이 갈린다.
//              덤: 지운 뒤 다시 켜는(esp_restart) 때에는 손이 이미 떨어져 있다. 칩은 ESP32 가 다시 켜져도 누름을
//              계속 세므로, 누른 채 다시 켜지다 꺼지는 일이 없다.
//   비용: 길게 누름에서 3초 안(누른 지 5초 안)에 떼야 한다. 켠 뒤 5초 동안은 전원 단추로 짝을 지울 수 없다.
//         뗀 뒤 0.1초 늦게 지운다. 길게 누름 직후 10ms 안쪽에 뗀 손, 떼면서 접점이 떨린 손은 지우지 않는다(다시 누른다).
//   탈출구: main.cpp 에서 powerKey.feed 를 부르는 switch 와 PEK 설정을 쓰는 줄을 지우면 앞선 판이다.
namespace touchui {

// AXP2101 의 전원 단추 설정. 자리는 XPowersLib(lewisxhe, XPowersAXP2101.hpp · XPowersParams.hpp)과 대조했다
// (Codex 1차 검토가 처음 판의 0x27 [3:2] · [1:0] 뒤바뀜을 잡았다).
struct PekConfig {
  // 레지스터 0x27: [1:0] 켜기 128 · 512 · 1000 · 2000ms, [3:2] 강제 끄기 4 · 6 · 8 · 10초,
  // [5:4] 길게 누름 알림 1 · 1.5 · 2 · 2.5초.
  static const uint8_t REG = 0x27;
  static const uint32_t IRQ_MS = 2000;  // 길게 누름 알림
  static const uint32_t ON_MS = 128;    // 켜기(M5Unified 와 같다)
  static const uint32_t OFF_MS = 6000;  // 강제 끄기

  // 시간을 레지스터 값으로. 표에 없는 시간이면 0xFF.
  static uint8_t encode(uint32_t irqMs, uint32_t onMs, uint32_t offMs) {
    const int irq = pick(irqMs, 1000, 1500, 2000, 2500);
    const int on = pick(onMs, 128, 512, 1000, 2000);
    const int off = pick(offMs, 4000, 6000, 8000, 10000);
    if (irq < 0 || on < 0 || off < 0) return 0xFF;
    return (uint8_t)((irq << 4) | (off << 2) | on);
  }
  static uint8_t value() { return encode(IRQ_MS, ON_MS, OFF_MS); }

  // IRQ 허용(0x41)과 상태(0x49, 1 을 써서 지운다)의 전원 단추 비트: bit0 · bit1 = 단추 신호의 오름 · 내림(누름과 뗌),
  // bit2 = 길게 누름, bit3 = 짧게 누름. 상태는 허용된 것만 적힌다(Codex 1차 검토, 데이터시트 기본값은 길게 누름 켜짐).
  // CoreS3 에서 칩의 IRQ 줄은 ESP32 에 닿지 않는다. 펌웨어가 상태를 읽어 본다.
  // 오름 · 내림 가운데 어느 쪽이 뗌인지는 확인 못 함: 길게 누름 뒤에 오는 첫 신호를 뗌으로 본다(누른 채로는 신호가 없다).
  static const uint8_t IRQ_EN_REG = 0x41;
  static const uint8_t IRQ_ST_REG = 0x49;
  static const uint8_t IRQ_EDGES = 0x03;
  static const uint8_t IRQ_LONG = 0x04;

 private:
  static int pick(uint32_t v, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    return v == a ? 0 : v == b ? 1 : v == c ? 2 : v == d ? 3 : -1;
  }
};

class PowerKeyGate {
 public:
  static const uint32_t BOOT_IGNORE_MS = 5000;   // 켠 뒤 이만큼은 길게 누름을 받지 않는다
  static const uint32_t RELEASE_MAX_MS = 3000;   // 길게 누름에서 이만큼 안에 떼야 지운다(누른 지 5초, 끄기 6초의 90% 안)
  static const uint32_t SETTLE_MS = 100;         // 첫 신호 뒤 이만큼 신호를 모아 뗌인지 떨림인지 가린다
  static const uint32_t GIVE_UP_MS = 10000;      // 길게 누름에서 이만큼 뗌이 없으면 그만 기다린다(지우지 않는다)

  enum class Verdict : uint8_t {
    None,
    Armed,        // 길게 누름을 받았다: 소리로 알리고 뗌을 기다린다(main 이 단추 신호를 켠다)
    PairReset,    // 제때 뗐다: 지금 지운다
    HeldTooLong,  // 늦게 뗐다: 끄려던 손으로 보고 지우지 않는다
    Bounce,       // 두 방향 신호가 왔다(접점 떨림): 지우지 않고 계속 기다린다
    NoRelease,    // 뗌이 끝내 오지 않았다: 지우지 않고 그만 기다린다
    IgnoredBoot,  // 켠 직후의 길게 누름이라 버렸다
  };

  // 매 틱 한 번 부른다. nowMs: 켠 뒤 지난 시간, longPress: 이번 틱에 칩이 길게 누름을 알려 왔는가,
  // edges: (기다리는 동안만 뜻이 있다) 이번 틱에 칩이 알려 온 단추 신호 비트(PekConfig::IRQ_EDGES 안)
  Verdict feed(uint32_t nowMs, bool longPress, uint8_t edges) {
    // 한 번 지나면 그대로 둔다: 시계가 한 바퀴(49.7일) 돌아 작은 값이 되어도 다시 막히지 않게.
    if (!booted_ && nowMs >= BOOT_IGNORE_MS) booted_ = true;
    if (pending_) return waitRelease(nowMs, (uint8_t)(edges & PekConfig::IRQ_EDGES));  // 기다리는 동안의 길게 누름은 버린다
    if (!longPress) return Verdict::None;
    if (!booted_) return Verdict::IgnoredBoot;
    pending_ = true;
    settling_ = false;
    armedAtMs_ = nowMs;
    return Verdict::Armed;
  }

  bool pending() const { return pending_; }

 private:
  Verdict waitRelease(uint32_t nowMs, uint8_t edges) {
    if (!settling_) {
      if (edges) {  // 첫 신호: 모으기 시작
        settling_ = true;
        bits_ = edges;
        edgeAtMs_ = nowMs;
        return Verdict::None;
      }
      if (!elapsedMs(nowMs, armedAtMs_, GIVE_UP_MS)) return Verdict::None;
      pending_ = false;
      return Verdict::NoRelease;
    }
    bits_ |= edges;
    if (!elapsedMs(nowMs, edgeAtMs_, SETTLE_MS)) return Verdict::None;
    settling_ = false;
    if (bits_ == PekConfig::IRQ_EDGES) return Verdict::Bounce;  // 두 방향: 떨림. 다음 신호를 기다린다
    pending_ = false;
    // 판정은 첫 신호(뗀 순간)의 시각으로 한다
    return elapsedMs(edgeAtMs_, armedAtMs_, RELEASE_MAX_MS + 1) ? Verdict::HeldTooLong : Verdict::PairReset;
  }

  bool booted_ = false;
  bool pending_ = false;
  bool settling_ = false;
  uint8_t bits_ = 0;
  uint32_t armedAtMs_ = 0;
  uint32_t edgeAtMs_ = 0;
};

}  // namespace touchui
