#include <common.h>

#ifndef FONT_ICON_GROUP
#define FONT_ICON_GROUP        data.font_IconGroupID
#define FONT_CHAR_WIDTH        data.font_charPixWidth
#define FONT_CHAR_HEIGHT       data.font_charPixHeight
#define FONT_PUNCT_WIDTH       data.font_puncPixWidth
#define FONT_CHARACTER_ICONS   data.font_characterIconID
#define FONT_BUTTON_SCALE      data.font_buttonScale
#define FONT_BUTTON_WIDTH      data.font_buttonPixWidth
#define FONT_BUTTON_HEIGHT     data.font_buttonPixHeight
#define FONT_INDENT_ICONS      data.font_indentIconID
#define FONT_INDENT_DIMENSIONS data.font_indentPixDimensions
#define FONT_COLORS            data.ptrColor
#endif

#ifndef FONT_DRAW_POLY_GT4
#define FONT_DRAW_POLY_GT4(icon, x, y, primMem, ot, c0, c1, c2, c3, transparency, scale)                                                                \
	DecalHUD_DrawPolyGT4((icon), (x), (y), (primMem), (ot), ColorCode_Load(&(c0)), ColorCode_Load(&(c1)), ColorCode_Load(&(c2)), ColorCode_Load(&(c3)), \
	                     (transparency), (scale))
#endif

#ifdef CTR_NATIVE
#include "platform/native_font.h"

enum
{
	DECAL_FONT_NATIVE_TEX_CODE = 0xb1000000u, // DR_PSYX_TEX: the override texture's id in the low 24 bits
	DECAL_FONT_NATIVE_TEX_TAG_LENGTH = 0x02000000u,
	DECAL_FONT_NATIVE_POLY_GT4_CODE = 0x3c000000u, // as DecalHUD_DrawPolyGT4's: opaque, textured, shaded
	DECAL_FONT_NATIVE_POLY_GT4_TAG_LENGTH = 0x0c000000u,
	DECAL_FONT_NATIVE_SEMI_TRANS = 0x02000000u,
	DECAL_FONT_NATIVE_TPAGE_BLEND_MASK = 0xff9fffffu, // as DecalHUD's: the blend mode bits cleared
	DECAL_FONT_NATIVE_EXPORT_EVERY = 4096, // lines drawn between looks at the launcher's copy of the letters
};

// A DR_PSYX_TEX packet: the textured packets after it sample `texture` (0 ends the override).
static void DecalFont_NativeTexture(struct PrimMem *primMem, u32 *ot, u32 texture)
{
	DR_PSYX_TEX *p = (DR_PSYX_TEX *)primMem->cursor;
	p->code[0] = DECAL_FONT_NATIVE_TEX_CODE | (texture & 0xffffffu);
	p->code[1] = (u32)NATIVE_FONT_UV_SIZE | ((u32)NATIVE_FONT_UV_SIZE << 16);
	p->tag = *ot | DECAL_FONT_NATIVE_TEX_TAG_LENGTH;
	*ot = CtrGpu_PrimToOTLink24(p);
	primMem->cursor = p + 1;
}

// HD text (Graphics > HD text, off by default): the icon drawn from its rebuilt, smooth copy in HD text's atlas, on
// the very quad the PS1's would take, in its colours. 0 when the PS1's is drawn (HD text off, or no room for it).
// guideChar: the letter it is, for the guide font; -1 for a button symbol, an accent or kana.
static int DecalFont_NativeIcon(struct Icon *icon, s32 posX, s32 posY, struct PrimMem *primMem, u32 *ot, Color *colors, s16 scale, s32 guideChar)
{
	return DecalHUD_NativeIcon(icon, posX, posY, primMem, ot, colors, 0, scale, guideChar);
}

// HD text's rebuild for any HUD icon (game/DecalHUD.c): the disc's own texels traced smooth, nothing new drawn.
// transparency: as DecalHUD's, 0 opaque, else the PS1 blend mode + 1.
int DecalHUD_NativeIcon(struct Icon *icon, s32 posX, s32 posY, struct PrimMem *primMem, u32 *ot, Color *colors, u8 transparency, s16 scale, s32 guideChar)
{
	u32 uv0, uv1, texture;
	s32 texW, texH, width, height, u, v;
	POLY_GT4 *p;
	Color c0, c1, c2, c3;

	if ((icon == NULL) || !NativeFont_Enabled())
	{
		return 0;
	}
	uv1 = CTR_ReadU32LE(&icon->texLayout.u1);
	uv0 = CTR_ReadU32LE(&icon->texLayout.u0);
	texW = (s32)((uv1 & 0xff) - (uv0 & 0xff));
	texH = (s32)icon->texLayout.v2 - (s32)((uv0 >> 8) & 0xff);
	if (!NativeFont_Icon(uv1 >> 16, uv0 >> 16, (s32)(uv0 & 0xff), (s32)((uv0 >> 8) & 0xff), texW, texH, guideChar, &u, &v))
	{
		return 0;
	}
	texture = NativeFont_Texture();
	width = (texW * scale) >> 12;
	height = (texH * scale) >> 12;
	c0 = ColorCode_Load(&colors[0]);
	c1 = ColorCode_Load(&colors[1]);
	c2 = ColorCode_Load(&colors[2]);
	c3 = ColorCode_Load(&colors[3]);

	// Linked to the front of the list, so drawn in the other order: texture on, the icon, texture off.
	DecalFont_NativeTexture(primMem, ot, 0);

	p = (POLY_GT4 *)primMem->cursor;
	CtrGpu_WriteColorCode(&p->r0, (ColorCode_GetPacked(&c0) & 0xffffffu) | DECAL_FONT_NATIVE_POLY_GT4_CODE | (transparency ? DECAL_FONT_NATIVE_SEMI_TRANS : 0u));
	CtrGpu_WriteColorCode(&p->r1, ColorCode_GetPacked(&c1));
	CtrGpu_WriteColorCode(&p->r2, ColorCode_GetPacked(&c2));
	CtrGpu_WriteColorCode(&p->r3, ColorCode_GetPacked(&c3));
	// The icon's own page and palette words keep the packet's page what the PS1 icon's was.
	CtrGpu_WritePackedUVWord(&p->u0, (uv0 & 0xffff0000u) | (u32)u | ((u32)v << 8));
	if (transparency)
	{
		uv1 = (uv1 & DECAL_FONT_NATIVE_TPAGE_BLEND_MASK) | (((u32)transparency - 1) << 21);
	}
	CtrGpu_WritePackedUVWord(&p->u1, (uv1 & 0xffff0000u) | (u32)(u + texW) | ((u32)v << 8));
	CtrGpu_WritePackedUV(&p->u2, (u16)((u32)u | ((u32)(v + texH) << 8)));
	CtrGpu_WritePackedUV(&p->u3, (u16)((u32)(u + texW) | ((u32)(v + texH) << 8)));
	p->x0 = (s16)posX;
	p->y0 = (s16)posY;
	p->x1 = (s16)(posX + width);
	p->y1 = (s16)posY;
	p->x2 = (s16)posX;
	p->y2 = (s16)(posY + height);
	p->x3 = (s16)(posX + width);
	p->y3 = (s16)(posY + height);
	p->tag = *ot | DECAL_FONT_NATIVE_POLY_GT4_TAG_LENGTH;
	*ot = CtrGpu_PrimToOTLink24(p);
	primMem->cursor = p + 1;

	DecalFont_NativeTexture(primMem, ot, texture);
	return 1;
}

// The launcher draws its menus with the same letters: each font's, rebuilt, written beside the guide fonts
// (platform/native_font.c skips any already written as they are).
static void DecalFont_NativeExport(s16 fontType)
{
	static s32 s_countdown;
	struct IconGroup *group;
	struct Icon **icons;

	if (!NativeFont_Enabled() || (--s_countdown > 0))
	{
		return;
	}
	s_countdown = DECAL_FONT_NATIVE_EXPORT_EVERY;
	for (s16 type = 0; type < FONT_NUM; type++)
	{
		s16 groupID = FONT_ICON_GROUP[type];
		if ((groupID < 0) || (groupID >= 0x11))
		{
			continue;
		}
		group = GAME_TRACKER->iconGroup[groupID];
		if (group == NULL)
		{
			continue;
		}
		icons = ICONGROUP_GETICONS(group);
		for (s32 c = NATIVE_FONT_FIRST; c <= NATIVE_FONT_LAST; c++)
		{
			u32 uv0, uv1;
			u16 iconID = FONT_CHARACTER_ICONS[c - 0x21];
			struct Icon *icon;
			if ((c == '@') || (c == '[') || (c == '^') || (c == '*') || (iconID > 0x7f) || (iconID >= group->numIcons))
			{
				continue;
			}
			icon = icons[iconID];
			if (icon == NULL)
			{
				continue;
			}
			uv1 = CTR_ReadU32LE(&icon->texLayout.u1);
			uv0 = CTR_ReadU32LE(&icon->texLayout.u0);
			NativeFont_ExportLetter(type, c, ((c == ':') || (c == '.')) ? FONT_PUNCT_WIDTH[type] : FONT_CHAR_WIDTH[type], FONT_CHAR_HEIGHT[type], uv1 >> 16, uv0 >> 16, (s32)(uv0 & 0xff),
			                        (s32)((uv0 >> 8) & 0xff), (s32)((uv1 & 0xff) - (uv0 & 0xff)),
			                        (s32)icon->texLayout.v2 - (s32)((uv0 >> 8) & 0xff));
		}
	}
	(void)fontType;
}
#endif

s32 DecalFont_GetLineWidthStrlen(char *str, s16 len, s16 fontType)
{
	s16 width = 0;
	while (*str != 0 && len != 0)
	{
		u8 c = *str;
		if (c == '@' || c == '[' || c == '^' || c == '*')
		{
			// NOTE(aalhendi): @, [, ^ and * encode circle, square, triangle and cross.
			width += FONT_CHAR_WIDTH[fontType] + FONT_BUTTON_WIDTH[fontType];
		}
		else if (c == ':' || c == '.')
		{
			width += FONT_PUNCT_WIDTH[fontType];
		}
		else if (c > 2)
		{
			width += FONT_CHAR_WIDTH[fontType];
		}
		str++;
		len--;
	}
	return width;
}


s32 DecalFont_GetLineWidth(char *str, s16 fontType)
{
	return (s16)DecalFont_GetLineWidthStrlen(str, -1, fontType);
}


void DecalFont_DrawLineStrlen(char *str, s16 len, s16 posX, s16 posY, s16 fontType, s16 flags)
{
	s16 x = posX;
	u8 *character;

	if (flags & JUSTIFY_CENTER)
	{
		x = posX - ((s16)DecalFont_GetLineWidthStrlen(str, len, fontType) >> 1);
	}
	else if (flags & JUSTIFY_RIGHT)
	{
		x = posX - DecalFont_GetLineWidthStrlen(str, len, fontType);
	}

#ifdef CTR_NATIVE
	DecalFont_NativeExport(fontType);
#endif
	flags &= 0xfff;
	for (character = (u8 *)str; *character != 0 && len != 0; character++, len--)
	{
		s16 extraX = 0;
		u16 iconID = 0xff;
		s16 extraY = 0;
		s16 iconGroupID = FONT_ICON_GROUP[fontType];
		Color *colors = (Color *)FONT_COLORS[flags];
		s16 charWidth = FONT_CHAR_WIDTH[fontType];
		s16 iconScale = FP(1.0);
		s32 rawCode = *character;
		// NOTE(aalhendi): Keep the raw byte separate from the classifier's retail scratch register.
		register s32 c CTR_PSX_REGISTER("$3") = rawCode;

		if (c == ':' || c == '.')
		{
			charWidth = FONT_PUNCT_WIDTH[fontType];
		}
		else if (c == '@' || c == '[' || c == '^' || c == '*')
		{
			// NOTE(aalhendi): Button glyphs have their own scale, baseline and neutral palette.
			iconScale = FONT_BUTTON_SCALE[fontType];
			extraY = FONT_BUTTON_HEIGHT[fontType];
			charWidth = FONT_CHAR_WIDTH[fontType] + FONT_BUTTON_WIDTH[fontType];
			colors = (Color *)FONT_COLORS[GRAY];
		}

		c = rawCode;
		if (c < 3)
		{
			// NOTE(aalhendi): Bytes 1 and 2 select zero-advance accent placeholders.
			s32 indentBase = fontType * 2 - 1;
			s16 *dimensions = FONT_INDENT_DIMENSIONS + fontType * 2;
			iconID = (u8)FONT_INDENT_ICONS[c + indentBase];
			extraX = dimensions[0];
			extraY = dimensions[1];
			charWidth = 0;
		}
		else if ((u32)(c - 0x21) < 0xdf && iconID == 0xff)
		{
			iconID = FONT_CHARACTER_ICONS[c - 0x21];
		}

		if (iconID != 0xff)
		{
			struct GameTracker *gGT;
			struct IconGroup *group;
			if (iconID > 0x7f)
			{
				// NOTE(aalhendi): High IDs select the reserved kana groups, not the normal font atlas.
				s16 kanaGroup;
				iconID -= 0x80;
				kanaGroup = 15;
				if (iconGroupID == 4)
				{
					kanaGroup = 14;
				}
				iconGroupID = kanaGroup;
			}
			gGT = GAME_TRACKER;
			group = gGT->iconGroup[iconGroupID];
#ifdef CTR_NATIVE
			// NOTE(aalhendi): Native can boot before every retail icon group is loaded.
			if (group != NULL)
#endif
			{
				if (iconID < group->numIcons)
				{
					struct Icon **icons = ICONGROUP_GETICONS(group);
#ifdef CTR_NATIVE
					if (DecalFont_NativeIcon(icons[iconID], x + extraX, posY + extraY, &gGT->backBuffer->primMem, gGT->pushBuffer_UI.ptrOT, colors,
					                         iconScale,
					                         ((iconGroupID == FONT_ICON_GROUP[fontType]) && (rawCode != '@') && (rawCode != '[') &&
					                          (rawCode != '^') && (rawCode != '*'))
					                             ? rawCode
					                             : -1))
					{
					}
					else
#endif
					FONT_DRAW_POLY_GT4(icons[iconID], x + extraX, posY + extraY, &gGT->backBuffer->primMem, gGT->pushBuffer_UI.ptrOT, colors[0], colors[1],
					                   colors[2], colors[3], 0, iconScale);
				}
			}
		}
		x += charWidth;
	}
}


void DecalFont_DrawLine(char *str, s16 posX, s16 posY, s16 fontType, s16 flags)
{
	DecalFont_DrawLineStrlen(str, -1, (s16)posX, (s16)posY, fontType, (s16)flags);
}


void DecalFont_DrawLineOT(char *str, s16 posX, s16 posY, s16 fontType, s16 flags, u32 *ot)
{
	struct GameTracker *gGT;
	u32 *backupOT;

	gGT = GAME_TRACKER;

	backupOT = gGT->pushBuffer_UI.ptrOT;
	gGT->pushBuffer_UI.ptrOT = ot;

	DecalFont_DrawLine(str, (s16)posX, (s16)posY, fontType, (s16)flags);

	// NOTE(aalhendi): Reload the tracker after drawing before restoring its UI table.
	GAME_TRACKER->pushBuffer_UI.ptrOT = backupOT;
}


s32 DecalFont_DrawMultiLineStrlen(char *str, s16 len, s16 posX, s16 posY, s16 maxPixLen, s16 fontType, s16 flags)
{
	s16 totalHeight = 0;
	char *cursor;
	char *lineStart;
	s16 remainingAtBreak;
	s16 lineWidth;

	do
	{
		cursor = str;
		remainingAtBreak = len;
		lineStart = str;
		// NOTE(aalhendi): CTR uses carriage returns for explicit line breaks.
		if (*str != '\r')
		{
			while (1)
			{
				if (*cursor == ' ' && len != 0)
				{
					cursor++;
					len--;
				}
				if (*cursor == 0 || len == 0)
				{
					break;
				}
				if (*cursor != ' ' && *cursor != '\r')
				{
					// NOTE(aalhendi): The word scanner keeps its own terminators and
					// short budget snapshot to retain the retail loop layout.
					s32 wordSpace = ' ';
					s32 wordReturn = '\r';
					while (1)
					{
						s16 remaining = len;
						if (remaining == 0)
						{
							break;
						}
						cursor++;
						len--;
						if (*cursor == 0 || *cursor == wordSpace || *cursor == wordReturn)
						{
							break;
						}
					}
				}
				lineWidth = DecalFont_GetLineWidthStrlen(lineStart, (s16)(cursor - lineStart), fontType);
				if (maxPixLen <= lineWidth)
				{
					break;
				}
				// NOTE(aalhendi): Accept only complete words that fit; retain their remaining byte budget.
				str = cursor;
				remainingAtBreak = len;
				if (*cursor == '\r')
				{
					break;
				}
			}
		}

		DecalFont_DrawLineStrlen(lineStart, (s16)(str - lineStart), posX, posY + totalHeight, fontType, flags);
		len = remainingAtBreak;
		totalHeight += FONT_CHAR_HEIGHT[fontType];
		if (*str == 0)
		{
			break;
		}
		if (len != 0)
		{
			str++;
			len--;
		}
		if (*str == 0 || len == 0)
		{
			break;
		}
	} while (1);
	return totalHeight;
}


s32 DecalFont_DrawMultiLine(char *str, s16 posX, s16 posY, s16 maxPixLen, s16 fontType, s16 flags)
{
	return (s16)DecalFont_DrawMultiLineStrlen(str, -1, (s16)posX, (s16)posY, (s16)maxPixLen, fontType, (s16)flags);
}
