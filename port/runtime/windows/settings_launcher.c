/* port/runtime/windows/settings_launcher.c: the first screen of halo2-settings.exe (settings_launcher.h).

   A small window of Windows's own controls: a few lists and check boxes for what a player changes most, and the buttons.
   A change is saved at once. All other settings are behind "Advanced settings", in the window of settings_window.c.

   items says what is on the screen, in the order of Tab, and choices_of what a list offers. An item whose setting the
   game's table does not have is left out, and the ones below it move up. */

#ifdef _WIN32

#include "../host_windows.h"
#include "../runtime.h"
#include "settings_folder.h"
#include "settings_launcher.h"
#include "settings_window_calls.h"

#define FULLSCREEN "HALO2_PORT_WINDOW_FULLSCREEN"
#define SIZE "HALO2_PORT_WINDOW_SCALE"
#define PICTURE "HALO2_PORT_PICTURE"
#define PICTURE_SCALE "HALO2_PORT_PICTURE_SCALE"
#define WIDESCREEN "HALO2_PORT_WIDESCREEN"
#define VIEW "HALO2_PORT_FIELD_OF_VIEW"
#define RATE "HALO2_PORT_FRAME_RATE"

enum
{
	WS_CAPTION = 0xc00000, WS_SYSMENU = 0x80000, WS_MINIMIZEBOX = 0x20000, WS_SIZEBOX = 0x40000,
	WS_MAXIMIZEBOX = 0x10000, SPI_GETWORKAREA = 0x30, SM_CXSCREEN = 0, SM_CYSCREEN = 1, SS_RIGHT = 2, CBN_SELCHANGE = 1, CBN_CLOSEUP = 8
};

/* The window's inside at 96 dots per inch: labels end where the column of controls begins. */
enum { WIDE = 460, MARGIN = 20, LABEL_WIDE = 100, COLUMN = 130, COLUMN_WIDE = 310, ID_ITEM = 5000 };

enum kind { LIST, CHECK, BUTTON };
enum { PICTURE_ROW, RATE_ROW, VIEW_ROW, SIZE_ROW, WIDE_ROW, FULL_ROW, SHADOWS_ROW, LIGHT_ROW, LEAN_ROW, RIFLE_ROW,
	KEYS, ADVANCED, RESET, QUIT, START, ITEMS };

static const struct item
{
	enum kind kind;
	const char *setting, *words;
	const char *ticked, *clear; /* a check box's two values */
} items[ITEMS] = {
	{LIST, PICTURE, "Picture:", NULL, NULL},
	{LIST, RATE, "Frame rate:", NULL, NULL},
	{LIST, VIEW, "Field of view:", NULL, NULL},
	{LIST, SIZE, "Window size:", NULL, NULL},
	{CHECK, WIDESCREEN, "Widescreen", "1", "0"},
	{CHECK, FULLSCREEN, "Full screen", "1", "0"},
	{CHECK, "HALO2_PORT_STENCIL_SHADOWS", "Stencil shadows", "1", "0"},
	{CHECK, "HALO2_PORT_MUZZLE_LIGHT", "Gunfire light", "1", "0"},
	{CHECK, "HALO2_PORT_LEAN", "Lean round corners", "1", "0"},
	{CHECK, "HALO2_PORT_RIFLE", "Single-shot battle rifle", "single", "burst"},
	{BUTTON, NULL, "Keyboard + mouse", NULL, NULL},
	{BUTTON, NULL, "Advanced settings", NULL, NULL},
	{BUTTON, NULL, "Reset to defaults", NULL, NULL},
	{BUTTON, NULL, "Exit", NULL, NULL},
	{BUTTON, NULL, "Start game", NULL, NULL},
};

/* CHOICES is the room of a list: the longest, the field of view's, and one for a value that it does not offer */
enum { CHOICES = 11, WORDS_ROOM = 96, SIZES = 4, VIEW_LEAST = 70, VIEW_MOST = 110, VIEW_STEP = 5 };
struct choice { char value[64], words[WORDS_ROOM]; };

static struct
{
	void *window, *label; /* NULL for an item that is left out */
	struct choice choices[CHOICES];
	int count, chosen;    /* of a list */
	int added;            /* 1 where what is chosen is the line for a value that the list does not offer */
} state[ITEMS];

static void *screen, *last_focus, *font;
static int dots = 96;

static int at(int size)
{
	return size * dots / 96;
}

static void text_set(void *window, const char *text)
{
	wide words[256];
	MultiByteToWideChar(UTF_8, 0, text, -1, words, 256);
	words[255] = 0;
	SetWindowTextW(window, words);
}

/* ---- the values ---- */

static void choice_put(int item, const char *value, const char *words)
{
	struct choice *choice = &state[item].choices[state[item].count++];
	snprintf(choice->value, sizeof(choice->value), "%s", value);
	snprintf(choice->words, sizeof(choice->words), "%s", words);
}

/* The room for a window's inside: the work area less the window's frame, as the game measures it for its largest. */
static void room_for_window(int *wide, int *high)
{
	struct box work = {0, 0, 0, 0}, frame = {0, 0, 0, 0};
	if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0) || work.right <= work.left || work.bottom <= work.top)
	{
		work.left = work.top = 0;
		work.right = GetSystemMetrics(SM_CXSCREEN);
		work.bottom = GetSystemMetrics(SM_CYSCREEN);
	}
	AdjustWindowRectEx(&frame, WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_SIZEBOX | WS_MAXIMIZEBOX, 0, 0);
	*wide = work.right - work.left - (frame.right - frame.left);
	*high = work.bottom - work.top - (frame.bottom - frame.top);
}

/* The window sizes that fit this screen: each is so many times the picture, whose height is the resolution. */
static void sizes_put(void)
{
	char *picture = port_launcher_value(PICTURE), *scale = port_launcher_value(PICTURE_SCALE);
	char *wide_picture = port_launcher_value(WIDESCREEN);
	int room_wide, room_high;
	const int drawn = atoi(scale);
	const int lines = atoi(picture) ? atoi(picture) : drawn >= 2 && drawn <= 6 ? 480 * drawn : 480;
	int times;
	room_for_window(&room_wide, &room_high);
	choice_put(SIZE_ROW, "auto", "Largest that fits");
	for (times = 1; times <= SIZES; times++)
	{
		const int high = lines * times;
		const int wide = strcmp(wide_picture, "1") == 0 ? (high * 16 + 4) / 9 : (high * 4 + 1) / 3;
		char value[8], words[WORDS_ROOM];
		if (wide > room_wide || high > room_high)
			break;
		snprintf(value, sizeof(value), "%d", times);
		snprintf(words, sizeof(words), "%d \xc3\x97 %d", wide, high);
		choice_put(SIZE_ROW, value, words);
	}
	free(picture);
	free(scale);
	free(wide_picture);
}

static void choices_of(int item)
{
	int degrees;
	state[item].count = 0;
	if (item == PICTURE_ROW)
	{
		choice_put(item, "", "Xbox (480p)");
		choice_put(item, "1080", "1080p");
		choice_put(item, "1440", "1440p");
		choice_put(item, "2160", "4K (2160p)");
	}
	else if (item == RATE_ROW)
	{
		choice_put(item, "30", "30 (Xbox)");
		choice_put(item, "60", "60");
		choice_put(item, "120", "120");
	}
	else if (item == VIEW_ROW)
	{
		/* (the console's own is what counts without a line) */
		choice_put(item, "", "70 (Xbox)");
		for (degrees = VIEW_LEAST + VIEW_STEP; degrees <= VIEW_MOST; degrees += VIEW_STEP)
		{
			char value[8];
			snprintf(value, sizeof(value), "%d", degrees);
			choice_put(item, value, value);
		}
	}
	else if (item == SIZE_ROW)
		sizes_put();
}

/* Fill the list of ITEM and choose what counts. A value that the list does not offer gets a line of its own at its end. */
static void list_refresh(int item, const char *value)
{
	int i, chosen = -1;
	choices_of(item);
	for (i = 0; i < state[item].count; i++)
		if (strcmp(state[item].choices[i].value, value) == 0)
			chosen = i;
	if (chosen < 0 && item == VIEW_ROW && strcmp(value, "70") == 0)
		chosen = 0;
	state[item].added = chosen < 0;
	if (chosen < 0)
	{
		char words[WORDS_ROOM];
		snprintf(words, sizeof(words), "%.60s (from settings.txt)", value);
		chosen = state[item].count;
		choice_put(item, value, words);
	}
	state[item].chosen = chosen;
	SendMessageW(state[item].window, CB_RESETCONTENT, 0, 0);
	for (i = 0; i < state[item].count; i++)
	{
		wide words[WORDS_ROOM];
		MultiByteToWideChar(UTF_8, 0, state[item].choices[i].words, -1, words, WORDS_ROOM);
		words[WORDS_ROOM - 1] = 0;
		SendMessageW(state[item].window, CB_ADDSTRING, 0, (intptr_t)words);
	}
	SendMessageW(state[item].window, CB_SETCURSEL, (uintptr_t)chosen, 0);
}

static void item_refresh(int item)
{
	char *value;
	if (!state[item].window || !items[item].setting)
		return;
	value = port_launcher_value(items[item].setting);
	if (items[item].kind == LIST)
		list_refresh(item, value);
	else
		SendMessageW(state[item].window, BM_SETCHECK, strcmp(value, items[item].ticked) == 0, 0);
	free(value);
}

int port_launcher_shows(const char *name)
{
	int i;
	for (i = 0; i < ITEMS; i++)
		if (items[i].setting && strcmp(items[i].setting, name) == 0)
			return 1;
	return 0;
}

void port_launcher_refresh(void)
{
	char *full;
	int i, windowed;
	if (!screen)
		return;
	for (i = 0; i < ITEMS; i++)
		item_refresh(i);
	full = port_launcher_value(FULLSCREEN);
	windowed = strcmp(full, "1") != 0;
	free(full);
	EnableWindow(state[SIZE_ROW].label, windowed);
	EnableWindow(state[SIZE_ROW].window, windowed);
	EnableWindow(state[START].window, port_play_there());
}

/* Puts VALUE into the control of ITEM's setting, writes the file and shows what counts now. */
static void item_put(int item, const char *value)
{
	/* A window size is a number of times the picture. One that was offered, and that the new picture no longer fits the
	   screen with, goes back to the largest in the same save. */
	const int sized = (item == PICTURE_ROW || item == WIDE_ROW) && state[SIZE_ROW].chosen > 0 && !state[SIZE_ROW].added;
	port_launcher_put(items[item].setting, value);
	if (sized)
	{
		item_refresh(SIZE_ROW);
		if (state[SIZE_ROW].added)
			port_launcher_put(SIZE, "auto");
	}
	port_launcher_save();
	port_launcher_refresh();
}

static void list_taken(int item)
{
	const int choice = (int)SendMessageW(state[item].window, CB_GETCURSEL, 0, 0);
	char value[sizeof(state[item].choices[0].value)];
	if (choice < 0 || choice >= state[item].count || choice == state[item].chosen)
		return;
	/* (a copy, as the list is filled again while the value is put) */
	memcpy(value, state[item].choices[choice].value, sizeof(value));
	item_put(item, value);
}

static void press(int item)
{
	int i;
	if (!state[item].window || !IsWindowEnabled(state[item].window))
		return;
	if (item == START)
		port_launcher_play();
	else if (item == KEYS)
		port_launcher_advanced(1);
	else if (item == ADVANCED)
		port_launcher_advanced(0);
	else if (item == RESET)
	{
		/* what is on this screen, and nothing else */
		for (i = 0; i < ITEMS; i++)
			if (state[i].window && items[i].setting)
				port_launcher_put(items[i].setting, "");
		port_launcher_save();
		port_launcher_refresh();
	}
	else if (item == QUIT)
		port_launcher_quit();
}

/* ---- the window's messages ---- */

static intptr_t __stdcall screen_procedure(void *window, unsigned message, uintptr_t wparam, intptr_t lparam)
{
	const int id = (int)(wparam & 0xffff), what = (int)(wparam >> 16 & 0xffff);
	int i;
	switch (message)
	{
	case WM_COMMAND:
		if (lparam && id >= ID_ITEM && id < ID_ITEM + ITEMS)
		{
			i = id - ID_ITEM;
			if (items[i].kind == BUTTON && what == BN_CLICKED)
				press(i);
			else if (items[i].kind == CHECK && what == BN_CLICKED)
				item_put(i, SendMessageW(state[i].window, BM_GETCHECK, 0, 0) ? items[i].ticked : items[i].clear);
			/* While a list is open, the arrows only look through it: what it closes with counts. */
			else if (items[i].kind == LIST && (what == CBN_CLOSEUP ||
				(what == CBN_SELCHANGE && !SendMessageW(state[i].window, CB_GETDROPPEDSTATE, 0, 0))))
				list_taken(i);
		}
		/* IsDialogMessageW sends these two for Enter and Esc. Enter presses the button that has the keyboard, and
		   elsewhere starts the game. */
		else if (id == IDOK)
		{
			for (i = KEYS; i < ITEMS; i++)
				if (state[i].window == GetFocus())
					break;
			press(i < ITEMS ? i : START);
		}
		else if (id == IDCANCEL)
			port_launcher_quit();
		return 0;
	case WM_ACTIVATE:
		if (!(wparam & 0xffff))
			last_focus = GetFocus();
		else if (screen && IsWindowVisible(window))
		{
			port_launcher_reread();
			if (last_focus)
				SetFocus(last_focus);
		}
		return 0;
	case WM_SYSCOMMAND:
		if ((wparam & 0xfff0) == SC_KEYMENU && !lparam)
			return 0;
		return DefWindowProcW(window, message, wparam, lparam);
	case WM_CLOSE:
		port_launcher_quit();
		return 0;
	default:
		return DefWindowProcW(window, message, wparam, lparam);
	}
}

/* ---- making it ---- */

/* A control of the window, at a place given at 96 dots per inch. Returns NULL if it cannot be made. */
static void *make(void *instance, const wide *kind, const char *text, unsigned long style, int left, int top, int width,
	int height, int id)
{
	void *window = CreateWindowExW(0, kind, L"", WS_CHILD | WS_VISIBLE | style, at(left), at(top), at(width), at(height),
		screen, (void *)(intptr_t)id, instance, NULL);
	if (!window)
		return NULL;
	SendMessageW(window, WM_SETFONT, (uintptr_t)font, 0);
	text_set(window, text);
	return window;
}

/* Put the controls under one another. Returns the height that they take, or 0 if one cannot be made. */
static int controls_make(void *instance)
{
	/* the buttons' places in their two rows */
	static const struct { int left, row, width; } buttons[] = {
		{MARGIN, 0, 134}, {MARGIN + 143, 0, 134}, {MARGIN + 286, 0, 134}, {MARGIN + 222, 1, 90}, {MARGIN + 320, 1, 100}};
	int i, top = 16, after = LIST;
	for (i = 0; i < ITEMS; i++)
	{
		const struct item *what = &items[i];
		if (what->setting && !port_launcher_has(what->setting))
			continue;
		if (what->kind == BUTTON && after != BUTTON)
			top += 14;
		if ((int)what->kind != after && what->kind != BUTTON)
			top += 4;
		after = (int)what->kind;
		if (what->kind == LIST)
		{
			state[i].label = make(instance, L"STATIC", what->words, SS_RIGHT | SS_NOPREFIX, MARGIN, top + 4, LABEL_WIDE, 18, 0);
			/* (the height is that of the list when it is open) */
			state[i].window = make(instance, L"COMBOBOX", "", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, COLUMN, top,
				COLUMN_WIDE, 300, ID_ITEM + i);
			if (!state[i].label)
				return 0;
			top += 31;
		}
		else if (what->kind == CHECK)
		{
			state[i].window = make(instance, L"BUTTON", what->words, WS_TABSTOP | BS_AUTOCHECKBOX, COLUMN, top, COLUMN_WIDE, 20,
				ID_ITEM + i);
			top += 24;
		}
		else
			state[i].window = make(instance, L"BUTTON", what->words, WS_TABSTOP | (i == START ? BS_DEFPUSHBUTTON : 0),
				buttons[i - KEYS].left, top + buttons[i - KEYS].row * 38, buttons[i - KEYS].width, 30, ID_ITEM + i);
		if (!state[i].window)
			return 0;
	}
	return top + 38 + 30 + 16;
}

void *port_launcher_make(void *instance)
{
	enum { STYLE = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN };
	struct window_class window_class;
	struct usual_fonts usual;
	struct box work = {0, 0, 0, 0}, outside = {0, 0, 0, 0};
	int high, system_dots, wide_outside, high_outside;
	void *context = GetDC(NULL);
	dots = system_dots = GetDeviceCaps(context, LOGPIXELSY);
	ReleaseDC(NULL, context);
	if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0))
	{
		work.right = GetSystemMetrics(SM_CXSCREEN);
		work.bottom = GetSystemMetrics(SM_CYSCREEN);
	}
	memset(&window_class, 0, sizeof(window_class));
	window_class.size = sizeof(window_class);
	window_class.procedure = screen_procedure;
	window_class.instance = instance;
	window_class.icon = LoadIconW(instance, OWN_ICON);
	window_class.cursor = LoadCursorW(NULL, IDC_ARROW);
	/* WNDCLASSEXW.hbrBackground takes a system color index plus one. */
	window_class.background = (void *)(intptr_t)(COLOR_BTNFACE + 1);
	window_class.name = L"Halo2PortStart";
	if (!RegisterClassExW(&window_class))
		return NULL;
	screen = CreateWindowExW(WS_EX_CONTROLPARENT, L"Halo2PortStart", L"Halo 2 Enhanced", STYLE, 0, 0, 100, 100, NULL, NULL,
		instance, NULL);
	if (!screen)
		return NULL;
	memset(&usual, 0, sizeof(usual));
	usual.size = sizeof(usual);
	SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(usual), &usual, 0);
	/* Smaller, font and all, where the screen has no room for it: 520 is its height at its fullest, with its title bar. */
	if (dots > (work.bottom - work.top) * 96 / 520)
	{
		dots = (work.bottom - work.top) * 96 / 520;
		usual.message.height = usual.message.height * dots / system_dots;
	}
	font = CreateFontIndirectW(&usual.message);
	high = controls_make(instance);
	if (!high)
		return NULL;
	outside.right = at(WIDE);
	outside.bottom = at(high);
	AdjustWindowRectEx(&outside, STYLE, 0, WS_EX_CONTROLPARENT);
	wide_outside = outside.right - outside.left;
	high_outside = outside.bottom - outside.top;
	SetWindowPos(screen, NULL, work.left + (work.right - work.left - wide_outside) / 2,
		work.top + (work.bottom - work.top - high_outside) / 2, wide_outside, high_outside, SWP_NOZORDER | SWP_NOACTIVATE);
	last_focus = state[START].window;
	return screen;
}

void port_launcher_show(void)
{
	port_launcher_refresh();
	ShowWindow(screen, SW_SHOWNORMAL);
	SetFocus(last_focus && IsWindowEnabled(last_focus) ? last_focus : state[ADVANCED].window);
}

#endif
