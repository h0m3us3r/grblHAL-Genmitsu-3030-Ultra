/*
  genmitsu_3030_ultra_display.c - read-only status screen on the Genmitsu offline Controller's TFT

  Part of grblHAL

  grblHAL is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  grblHAL is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with grblHAL. If not, see <http://www.gnu.org/licenses/>.

  The Controller pendant (on the "Controller" header) carries an ILI9341 240x320 TFT on SPI2 (SCK PB13, MOSI PB15,
  MISO PB14, CS PB12, D/C PB9), shared with its SD card (CS PB1) and the board's SPI NOR flash. Without this module the
  panel keeps showing the vendor bootloader's last frame, or noise when plugged in later.

  Display only - the Controller's keys and knob are ignored. Everything runs as short foreground tasks: a staged init
  (no blocking delays), a chunked clear and per-character diff redraws ~7x per second, so step generation (interrupt
  driven) is unaffected and the foreground is only borrowed for a few ms at a time.
*/

#include "driver.h"

#if defined(BOARD_GENMITSU_3030_ULTRA) && GENMITSU_DISPLAY_ENABLE

#include <stdio.h>
#include <string.h>

#include "grbl/hal.h"
#include "grbl/task.h"
#include "grbl/state_machine.h"
#include "grbl/alarms.h"
#include "grbl/gcode.h"
#include "grbl/stepper.h"
#include "grbl/core_handlers.h"

#include "genmitsu_font8x16.h"

#define LCD_W 240
#define LCD_H 320
#define MARGIN_X 8                      // keep-out border: the Controller bezel hides the panel edges
#define MARGIN_Y 6

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define C_BLACK   0x0000
#define C_WHITE   0xFFFF
#define C_GREY    RGB565(140, 140, 140)
#define C_DGREY   RGB565(40, 40, 40)
#define C_HEADER  RGB565(0, 40, 90)
#define C_GREEN   RGB565(0, 170, 60)
#define C_BLUE    RGB565(0, 90, 220)
#define C_YELLOW  RGB565(240, 200, 0)
#define C_CYAN    RGB565(0, 190, 210)
#define C_MAGENTA RGB565(190, 0, 190)
#define C_RED     RGB565(220, 0, 0)
#define C_ORANGE  RGB565(240, 120, 0)

#define CS_LOW()   (GPIOB->BRR  = GPIO_PIN_12)
#define CS_HIGH()  (GPIOB->BSRR = GPIO_PIN_12)
#define DC_CMD()   (GPIOB->BRR  = GPIO_PIN_9)
#define DC_DATA()  (GPIOB->BSRR = GPIO_PIN_9)

#define UPDATE_MS        200         // status snapshot period (5 Hz); drawing a snapshot never chases newer values
#define SLICE_GAP_MS     2           // pause between budgeted slices, grblHAL runs in between
#define FILL_ROWS        6           // rows per fill slice: 240*6 px, ~1.3 ms at 18 MHz

// ---- SPI2 / panel primitives -------------------------------------------------------------------------------------

static inline uint8_t spi_xfer (uint8_t b)
{
    while(!(SPI2->SR & SPI_SR_TXE));
    *(volatile uint8_t *)&SPI2->DR = b;
    while(!(SPI2->SR & SPI_SR_RXNE));
    return *(volatile uint8_t *)&SPI2->DR;
}

static inline void spi_tx (uint8_t b)
{
    while(!(SPI2->SR & SPI_SR_TXE));
    *(volatile uint8_t *)&SPI2->DR = b;
}

static inline void spi_flush (void)
{
    while(!(SPI2->SR & SPI_SR_TXE));
    while(SPI2->SR & SPI_SR_BSY);
    (void)SPI2->DR; (void)SPI2->SR;  // clear RXNE/OVR from the transmit-only bursts
}

static void lcd_cmd (uint8_t cmd, const uint8_t *data, uint8_t len)
{
    CS_LOW();
    DC_CMD();
    spi_tx(cmd);
    spi_flush();
    DC_DATA();
    while(len--)
        spi_tx(*data++);
    spi_flush();
    CS_HIGH();
}

static void lcd_read (uint8_t cmd, uint8_t *buf, uint8_t len)
{
    CS_LOW();
    DC_CMD();
    spi_tx(cmd);
    spi_flush();
    DC_DATA();
    SPI2->CR1 &= ~SPI_CR1_SPE;          // reads are specified at <= 6.6 MHz: drop to fPCLK/8
    SPI2->CR1 = (SPI2->CR1 & ~SPI_CR1_BR) | SPI_CR1_BR_1;
    SPI2->CR1 |= SPI_CR1_SPE;
    while(len--)
        *buf++ = spi_xfer(0x00);
    CS_HIGH();
    SPI2->CR1 &= ~SPI_CR1_SPE;
    SPI2->CR1 &= ~SPI_CR1_BR;           // back to fPCLK/2 = 18 MHz for writes
    SPI2->CR1 |= SPI_CR1_SPE;
}

static void lcd_window (uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint8_t ca[4] = { x >> 8, x & 0xFF, (x + w - 1) >> 8, (x + w - 1) & 0xFF };
    uint8_t ra[4] = { y >> 8, y & 0xFF, (y + h - 1) >> 8, (y + h - 1) & 0xFF };

    lcd_cmd(0x2A, ca, 4);
    lcd_cmd(0x2B, ra, 4);
    CS_LOW();
    DC_CMD();
    spi_tx(0x2C);                       // RAMWR, pixel data follows with CS held low
    spi_flush();
    DC_DATA();
}

static void lcd_fill (uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t c)
{
    uint32_t n = (uint32_t)w * h;
    uint8_t hi = c >> 8, lo = c & 0xFF;

    lcd_window(x, y, w, h);
    while(n--) {
        spi_tx(hi);
        spi_tx(lo);
    }
    spi_flush();
    CS_HIGH();
}

static void lcd_char (uint16_t x, uint16_t y, char ch, uint8_t scale, uint16_t fg, uint16_t bg)
{
    if(ch < 32 || ch > 126)
        ch = '?';

    const uint8_t *glyph = font8x16[ch - 32];

    lcd_window(x, y, 8 * scale, 16 * scale);
    for(uint_fast8_t row = 0; row < 16; row++) {
        for(uint_fast8_t sy = 0; sy < scale; sy++) {
            uint8_t bits = glyph[row];
            for(uint_fast8_t col = 0; col < 8; col++) {
                uint16_t c = (bits & 0x80) ? fg : bg;
                bits <<= 1;
                for(uint_fast8_t sx = 0; sx < scale; sx++) {
                    spi_tx(c >> 8);
                    spi_tx(c & 0xFF);
                }
            }
        }
    }
    spi_flush();
    CS_HIGH();
}

// Right-aligned fixed-point text via grblHAL's ftoa() (newlib-nano printf has no %f).
static void fmt_num (char *out, uint8_t width, float v, uint8_t decimals)
{
    char *t = ftoa(v, decimals);
    size_t n = strlen(t);
    if(n > width) n = width;
    memset(out, ' ', width - n);
    memcpy(out + width - n, t, n);
    out[width] = '\0';
}

// ---- foreground time budget -------------------------------------------------------------------------------------
// grblHAL refills the step segment buffer (~100 ms of motion) from the foreground, so no single display call may hold
// the CPU for long: each call stops once ~2 ms are used and continues 2 ms later, letting grblHAL run in between.
// Measured worst case before budgeting: 69.5 ms (first full-screen draw).

#define BUDGET_US 2000
static uint32_t budget_t0;

static inline bool over_budget (void)
{
    return DWT->CYCCNT - budget_t0 > (SystemCoreClock / 1000000) * BUDGET_US;
}

// ---- text fields with per-character diffing (resumable) -----------------------------------------------------------

typedef struct {
    uint16_t x, y;
    uint8_t scale, len;
    uint16_t fg, bg;
    char shown[31];                     // what is on the panel; 0 = unknown/dirty
    char target[31];                    // frozen snapshot to draw
    uint16_t tfg, tbg;
} field_t;

// Draw the differing characters of a field; returns false if the time budget ran out (the rest is drawn next call).
static bool field_set (field_t *f, const char *text, uint16_t fg, uint16_t bg)
{
    char buf[31];
    size_t n = strlen(text);

    memset(buf, ' ', f->len);
    memcpy(buf, text, n > f->len ? f->len : n);

    if(f->fg != fg || f->bg != bg) {
        f->fg = fg;
        f->bg = bg;
        memset(f->shown, 0, sizeof(f->shown));
    }

    for(uint_fast8_t i = 0; i < f->len; i++) {
        if(f->shown[i] != buf[i]) {
            if(over_budget())
                return false;
            lcd_char(f->x + i * 8 * f->scale, f->y, buf[i], f->scale, fg, bg);
            f->shown[i] = buf[i];
        }
    }

    return true;
}

// Layout inside the keep-out border: 224 px usable width = 28 small (8 px), 14 large (16 px) or 9 huge (24 px) chars.
//                                  x         y   scale len
static field_t f_title   = { MARGIN_X,   6, 1, 28 };
static field_t f_state   = { MARGIN_X,  28, 3,  9 };     // 216 x 48 px
static field_t f_reason  = { MARGIN_X,  82, 1, 28 };
static field_t f_label   = { MARGIN_X, 104, 1, 28 };
static field_t f_axis[3] = { { MARGIN_X, 124, 2, 14 }, { MARGIN_X, 160, 2, 14 }, { MARGIN_X, 196, 2, 14 } };
static field_t f_mpos    = { MARGIN_X, 236, 1, 28 };
static field_t f_info    = { MARGIN_X, 258, 1, 28 };
static field_t f_info2   = { MARGIN_X, 276, 1, 28 };
static field_t f_footer  = { MARGIN_X, 296, 1, 28 };     // ends at y 311, inside the bottom margin

static field_t *const fields[] = { &f_title, &f_state, &f_reason, &f_label, &f_axis[0], &f_axis[1], &f_axis[2],
                                   &f_mpos, &f_info, &f_info2, &f_footer };

static void invalidate_all (void)
{
    for(uint_fast8_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
        memset(fields[i]->shown, 0, sizeof(fields[i]->shown));
}


// ---- screen content ----------------------------------------------------------------------------------------------

static void state_look (sys_state_t state, const char **name, uint16_t *fg, uint16_t *bg)
{
    *fg = C_WHITE;
    if(state & STATE_ESTOP)            { *name = " E-STOP";  *bg = C_RED; }
    else if(state & STATE_ALARM)       { *name = "  ALARM";   *bg = C_RED; }
    else if(state & STATE_HOMING)      { *name = " HOMING";  *bg = C_MAGENTA; }
    else if(state & STATE_CYCLE)       { *name = "   RUN";    *bg = C_BLUE; }
    else if(state & STATE_HOLD)        { *name = "   HOLD";   *bg = C_YELLOW; *fg = C_BLACK; }
    else if(state & STATE_JOG)         { *name = "   JOG";    *bg = C_CYAN;   *fg = C_BLACK; }
    else if(state & STATE_SAFETY_DOOR) { *name = "   DOOR";   *bg = C_ORANGE; }
    else if(state & STATE_TOOL_CHANGE) { *name = "   TOOL";   *bg = C_ORANGE; }
    else if(state & STATE_SLEEP)       { *name = "  SLEEP";   *bg = C_DGREY; }
    else if(state & STATE_CHECK_MODE)  { *name = "  CHECK";   *bg = C_DGREY; }
    else                               { *name = "   IDLE";   *bg = C_GREEN; }
}

static void field_target (field_t *f, const char *text, uint16_t fg, uint16_t bg)
{
    strncpy(f->target, text, sizeof(f->target) - 1);
    f->target[sizeof(f->target) - 1] = '\0';
    f->tfg = fg;
    f->tbg = bg;
}

static void snapshot (void)
{
    char buf[40];
    const char *name;
    uint16_t fg, bg;
    sys_state_t state = state_get();

    field_target(&f_title, " grblHAL   Genmitsu 3030", C_WHITE, C_HEADER);

    state_look(state, &name, &fg, &bg);
    field_target(&f_state, name, fg, bg);

    if(state & STATE_ESTOP)
        strcpy(buf, "Release E-stop, then reset");
    else if(state & STATE_ALARM) {
        const char *d = alarms_get_description(sys.alarm);
        snprintf(buf, sizeof(buf), "ALARM:%d %s", (int)sys.alarm, d ? d : "");
    } else
        *buf = '\0';
    field_target(&f_reason, buf, C_YELLOW, C_BLACK);

    float mpos[N_AXIS];
    int32_t steps[N_AXIS];
    memcpy(steps, sys.position, sizeof(steps));
    system_convert_array_steps_to_mpos(mpos, steps);

    snprintf(buf, sizeof(buf), "WPos  %s", gc_coord_system_to_str(gc_state.modal.g5x_offset.id));
    field_target(&f_label, buf, C_GREY, C_BLACK);

    static const char axis[3] = { 'X', 'Y', 'Z' };
    for(uint_fast8_t i = 0; i < 3; i++) {
        float wpos = mpos[i] - gc_get_offset(i, true);
        if(wpos > -0.0005f && wpos < 0.0005f)
            wpos = 0.0f;                    // no "-0.000"
        buf[0] = axis[i];
        fmt_num(buf + 1, 10, wpos, 3);
        field_target(&f_axis[i], buf, C_WHITE, C_BLACK);
    }

    strcpy(buf, "M");
    for(uint_fast8_t i = 0; i < 3; i++) {
        buf[strlen(buf) + 1] = '\0';
        buf[strlen(buf)] = ' ';
        fmt_num(buf + strlen(buf), 8, mpos[i], 2);
    }
    field_target(&f_mpos, buf, C_GREY, C_BLACK);

    snprintf(buf, sizeof(buf), "F %-6d  %s", (int)(st_get_realtime_rate() + 0.5f),
             sys.homed.mask == AXES_BITMASK ? "homed" : "NOT homed");
    field_target(&f_info, buf, C_WHITE, C_BLACK);

    control_signals_t sig = hal.control.get_state();
    limit_signals_t lim = hal.limits.get_state();
    snprintf(buf, sizeof(buf), "Pn %c%c%c%c%c", lim.min.x ? 'X' : '-', lim.min.y ? 'Y' : '-', lim.min.z ? 'Z' : '-',
             hal.probe.get_state && hal.probe.get_state().triggered ? 'P' : '-', sig.e_stop ? 'E' : '-');
    field_target(&f_info2, buf, C_GREY, C_BLACK);

    field_target(&f_footer, "USB 115200 - display only", C_DGREY, C_BLACK);

}

// Draw the current snapshot in priority order; false = time budget ran out, continue in the next slice.
static bool draw_status (void)
{
    for(uint_fast8_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        if(!field_set(fields[i], fields[i]->target, fields[i]->tfg, fields[i]->tbg))
            return false;
    }
    return true;
}

// ---- staged, non-blocking bring-up and the periodic update ------------------------------------------------------

static const uint8_t init_seq[] = {     // SainSmart's ILI9341 sequence (GRBL32 V3.7 Src/lcd.c): cmd, len, data...
    0xCF, 3, 0x00, 0xC3, 0x30,
    0xED, 4, 0x64, 0x03, 0x12, 0x81,
    0xE8, 3, 0x85, 0x00, 0x78,
    0xCB, 5, 0x39, 0x2C, 0x00, 0x34, 0x02,
    0xF7, 1, 0x20,
    0xEA, 2, 0x00, 0x00,
    0xC0, 1, 0x1B,
    0xC1, 1, 0x12,
    0xC5, 2, 0x32, 0x3C,
    0xC7, 1, 0xAF,
    0x36, 1, 0x08,                      // MADCTL: portrait, BGR (SainSmart's final orientation)
    0x3A, 1, 0x55,                      // 16 bit/pixel
    0xB1, 2, 0x00, 0x1B,
    0xB4, 1, 0x04,
    0xB6, 2, 0x0A, 0xA2,
    0xF6, 2, 0x01, 0x30,
    0xF2, 1, 0x00,
    0x26, 1, 0x01,
    0xE0, 15, 0x0F, 0x1D, 0x1A, 0x0A, 0x0D, 0x07, 0x49, 0x66, 0x3B, 0x07, 0x11, 0x01, 0x09, 0x05, 0x04,
    0xE1, 15, 0x00, 0x18, 0x1D, 0x02, 0x0F, 0x04, 0x36, 0x13, 0x4C, 0x07, 0x13, 0x0F, 0x2E, 0x2F, 0x05,
    0x00
};

static uint16_t clear_row = LCD_H;      // < LCD_H while the initial clear is in progress
static bool running = false, paused = false, dispon_pending = false, drawing = false;
static uint32_t dispon_due_ms, next_snapshot_ms;


// Instrumentation (DWT cycle counter): cost of every display slice, and the grblHAL main-loop heartbeat
// (on_execute_realtime calls/s), so the display's impact can be measured with $LCD and compared via $LCDOFF/$LCDON.
static struct {
    uint32_t calls, max_cyc;
    uint64_t sum_cyc;
    uint32_t rt_calls, rt_rate, window_start_ms, busy_cyc_window, busy_permille;
} st;
static on_execute_realtime_ptr on_execute_realtime;

static void onExecuteRealtime (sys_state_t state)
{
    st.rt_calls++;
    uint32_t now = hal.get_elapsed_ticks();
    if(now - st.window_start_ms >= 1000) {
        st.rt_rate = st.rt_calls * 1000 / (now - st.window_start_ms);
        st.busy_permille = (uint32_t)((uint64_t)st.busy_cyc_window * 1000 / ((uint64_t)SystemCoreClock * (now - st.window_start_ms) / 1000));
        st.rt_calls = 0;
        st.busy_cyc_window = 0;
        st.window_start_ms = now;
    }
    on_execute_realtime(state);
}

static void send_config (void)
{
    const uint8_t *p = init_seq;

    while(*p) {
        lcd_cmd(p[0], p + 2, p[1]);
        p += 2 + p[1];
    }
    lcd_cmd(0x11, NULL, 0);             // SLPOUT: next command >= 5 ms later, so DISPON is deferred
    dispon_pending = true;
    dispon_due_ms = hal.get_elapsed_ticks() + 10;
}

// Manual re-init ($LCD / $LCDON), e.g. after plugging the Controller in while running: re-send the panel configuration,
// clear it in budgeted chunks and redraw everything. Never done automatically - normal operation only redraws
// characters that changed.
static void soft_refresh (void)
{
    send_config();
    clear_row = 0;
    invalidate_all();
}

static void update (void *data)
{
    budget_t0 = DWT->CYCCNT;

    if(paused) {
        task_add_delayed(update, NULL, UPDATE_MS);
        return;
    }

    uint32_t now = hal.get_elapsed_ticks();
    bool more = false;

    if(dispon_pending) {
        if((int32_t)(now - dispon_due_ms) >= 0) {
            lcd_cmd(0x29, NULL, 0);     // DISPON
            dispon_pending = false;
        }
        more = true;
    } else if(clear_row < LCD_H) {
        lcd_fill(0, clear_row, LCD_W, FILL_ROWS, C_BLACK);
        clear_row += FILL_ROWS;
        more = true;
    } else if(drawing) {
        drawing = !draw_status();
        more = drawing;
    } else if((int32_t)(now - next_snapshot_ms) >= 0) {
        snapshot();                     // freeze what to show for this period...
        next_snapshot_ms = now + UPDATE_MS;
        drawing = !draw_status();       // ...and draw it in budgeted slices, then idle until the next period
        more = drawing;
    }

    uint32_t wait = SLICE_GAP_MS;
    if(!more) {
        int32_t to_next = (int32_t)(next_snapshot_ms - now);
        wait = to_next < (int32_t)SLICE_GAP_MS ? SLICE_GAP_MS : (uint32_t)to_next;
    }
    task_add_delayed(update, NULL, wait);

    uint32_t dt = DWT->CYCCNT - budget_t0;
    st.calls++;
    st.sum_cyc += dt;
    st.busy_cyc_window += dt;
    if(dt > st.max_cyc)
        st.max_cyc = dt;
}

static void stage_on (void *data)
{
    lcd_cmd(0x29, NULL, 0);             // DISPON
    clear_row = 0;
    invalidate_all();
    if(!running) {
        running = true;
        task_add_delayed(update, NULL, 10);
    }
}

static void stage_config (void *data)
{
    send_config();
    dispon_pending = false;             // the full bring-up waits the whole 120 ms instead
    task_add_delayed(stage_on, NULL, 130);
}

static void stage_reset (void *data)
{
    lcd_cmd(0x01, NULL, 0);             // SWRESET, needs 120 ms if it was awake
    task_add_delayed(stage_config, NULL, 150);
}

// $LCD: panel read-back + timing stats since the last $LCD (and a soft refresh). $LCDOFF / $LCDON: pause / resume.
static status_code_t cmd_lcd (sys_state_t state, char *args)
{
    char buf[110];
    uint8_t id[4] = {0};

    lcd_read(0xD3, id, 4);              // RDID4: "dummy, 00, 93, 41" on an ILI9341 if its SDO is wired (it is not here)
    uint32_t mhz = SystemCoreClock / 1000000;
    snprintf(buf, sizeof(buf), "[LCD:%s ID4=%02X%02X%02X%02X slices=%lu avg_us=%lu max_us=%lu fg_busy=%lu.%lu%% rt_loop_hz=%lu]" ASCII_EOL,
              paused ? "paused" : "running", id[0], id[1], id[2], id[3],
              (unsigned long)st.calls, (unsigned long)(st.calls ? (uint32_t)(st.sum_cyc / st.calls) / mhz : 0),
              (unsigned long)(st.max_cyc / mhz), (unsigned long)(st.busy_permille / 10), (unsigned long)(st.busy_permille % 10),
              (unsigned long)st.rt_rate);
    hal.stream.write(buf);

    st.calls = 0; st.sum_cyc = 0; st.max_cyc = 0;   // stats are per report
    if(!paused)
        soft_refresh();

    return Status_OK;
}

static status_code_t cmd_lcd_off (sys_state_t state, char *args)
{
    paused = true;
    return Status_OK;
}

static status_code_t cmd_lcd_on (sys_state_t state, char *args)
{
    paused = false;
    st.calls = 0; st.sum_cyc = 0; st.max_cyc = 0;
    soft_refresh();
    return Status_OK;
}

static void lcd_start (void *data)
{
    stage_reset(NULL);
}

void genmitsu_display_init (void)
{
    static const sys_command_t lcd_command_list[] = {
        { "LCD", cmd_lcd, { .noargs = On, .allow_blocking = On }, { .str = "Controller display: timing stats + refresh" } },
        { "LCDOFF", cmd_lcd_off, { .noargs = On, .allow_blocking = On }, { .str = "pause Controller display updates" } },
        { "LCDON", cmd_lcd_on, { .noargs = On, .allow_blocking = On }, { .str = "resume Controller display updates" } }
    };
    static sys_commands_t lcd_commands = {
        .n_commands = sizeof(lcd_command_list) / sizeof(sys_command_t),
        .commands = lcd_command_list
    };

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_SPI2_CLK_ENABLE();

    // Deselect everything on the shared bus before driving it: SD (PB1), panel (PB12), and PC8 (high in the vendor fw:
    // the SPI NOR chip select or the backlight - high is safe for either). D/C (PB9) idles high.
    GPIOB->BSRR = GPIO_PIN_1 | GPIO_PIN_9 | GPIO_PIN_12;
    GPIOC->BSRR = GPIO_PIN_8;

    GPIO_InitTypeDef gpio = {
        .Pin = GPIO_PIN_1 | GPIO_PIN_9 | GPIO_PIN_12,
        .Mode = GPIO_MODE_OUTPUT_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_HIGH
    };
    HAL_GPIO_Init(GPIOB, &gpio);

    gpio.Pin = GPIO_PIN_8;
    HAL_GPIO_Init(GPIOC, &gpio);

    gpio.Pin = GPIO_PIN_13 | GPIO_PIN_15;
    gpio.Mode = GPIO_MODE_AF_PP;
    HAL_GPIO_Init(GPIOB, &gpio);

    gpio.Pin = GPIO_PIN_14;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOB, &gpio);

    // Master, mode 0, 8 bit, software NSS, fPCLK1/2 = 18 MHz (SainSmart ran this panel at 27 MHz).
    SPI2->CR1 = 0;
    SPI2->CR2 = 0;
    SPI2->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI;
    SPI2->CR1 |= SPI_CR1_SPE;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;     // DWT cycle counter for the timing stats
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    on_execute_realtime = grbl.on_execute_realtime;
    grbl.on_execute_realtime = onExecuteRealtime;

    system_register_commands(&lcd_commands);
    task_run_on_startup(lcd_start, NULL);
}

#endif
