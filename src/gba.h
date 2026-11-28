/* Rolling Rob GBA: the hardware registers and types this port uses. */
#ifndef GBA_H
#define GBA_H
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;

#define IWRAM_CODE __attribute__((section(".iwram"), long_call, target("arm")))
#define EWRAM_DATA __attribute__((section(".ewram")))
#define EWRAM_BSS __attribute__((section(".sbss")))

#define REG16(a) (*(volatile u16 *)(a))
#define REG32(a) (*(volatile u32 *)(a))

#define REG_DISPCNT REG16(0x04000000)
#define REG_DISPSTAT REG16(0x04000004)
#define REG_VCOUNT REG16(0x04000006)
#define REG_BGCNT(n) REG16(0x04000008 + 2 * (n))
#define REG_BGHOFS(n) REG16(0x04000010 + 4 * (n))
#define REG_BGVOFS(n) REG16(0x04000012 + 4 * (n))
#define REG_WIN0H REG16(0x04000040)
#define REG_WIN1H REG16(0x04000042)
#define REG_WIN0V REG16(0x04000044)
#define REG_WIN1V REG16(0x04000046)
#define REG_WININ REG16(0x04000048)
#define REG_WINOUT REG16(0x0400004A)
#define REG_BLDCNT REG16(0x04000050)
#define REG_BLDALPHA REG16(0x04000052)
#define REG_BLDY REG16(0x04000054)
#define REG_DMA3SAD REG32(0x040000D4)
#define REG_DMA3DAD REG32(0x040000D8)
#define REG_DMA3CNT REG32(0x040000DC)
#define REG_DMA0SAD REG32(0x040000B0)
#define REG_DMA0DAD REG32(0x040000B4)
#define REG_DMA0CNT REG32(0x040000B8)
#define REG_KEYINPUT REG16(0x04000130)
#define REG_IE REG16(0x04000200)
#define REG_IF REG16(0x04000202)
#define REG_WAITCNT REG16(0x04000204)
#define REG_IME REG16(0x04000208)

#define MEM_PAL ((volatile u16 *)0x05000000)      /* BG palettes */
#define MEM_PAL_OBJ ((volatile u16 *)0x05000200)  /* OBJ palettes */
#define MEM_VRAM ((volatile u16 *)0x06000000)
#define MEM_OAM ((volatile u16 *)0x07000000)

/* VRAM: 16 KB character blocks, 2 KB screen blocks */
#define CHAR_BASE(n) ((volatile u16 *)(0x06000000 + (n) * 0x4000))
#define SCREEN_BASE(n) ((volatile u16 *)(0x06000000 + (n) * 0x800))
#define OBJ_TILES ((volatile u16 *)0x06010000)

#define DCNT_MODE0 0x0000
#define DCNT_OBJ_1D 0x0040
#define DCNT_BLANK 0x0080
#define DCNT_BG(n) (0x0100 << (n))
#define DCNT_OBJ 0x1000
#define DCNT_WIN0 0x2000
#define DCNT_WIN1 0x4000

#define KEY_A 0x0001
#define KEY_B 0x0002
#define KEY_SELECT 0x0004
#define KEY_START 0x0008
#define KEY_RIGHT 0x0010
#define KEY_LEFT 0x0020
#define KEY_UP 0x0040
#define KEY_DOWN 0x0080
#define KEY_R 0x0100
#define KEY_L 0x0200

static inline u16 keys_held(void) { return ~REG_KEYINPUT & 0x03FF; }

static inline void dma3_copy16(volatile void *dst, const void *src, u32 halfwords)
{
    REG_DMA3SAD = (u32)src;
    REG_DMA3DAD = (u32)dst;
    REG_DMA3CNT = halfwords | 0x80000000;
}

static inline void dma3_copy32(volatile void *dst, const void *src, u32 words)
{
    REG_DMA3SAD = (u32)src;
    REG_DMA3DAD = (u32)dst;
    REG_DMA3CNT = words | 0x84000000;
}

static inline void dma3_fill32(volatile void *dst, u32 value, u32 words)
{
    static volatile u32 fill;
    fill = value;
    REG_DMA3SAD = (u32)&fill;
    REG_DMA3DAD = (u32)dst;
    REG_DMA3CNT = words | 0x85000000;   /* fixed source */
}

static inline void vblank_wait(void)
{
    __asm__ volatile("swi 0x05" ::: "r0", "r1", "r2", "r3", "memory");
}

extern volatile u32 vblank_count;
#endif
