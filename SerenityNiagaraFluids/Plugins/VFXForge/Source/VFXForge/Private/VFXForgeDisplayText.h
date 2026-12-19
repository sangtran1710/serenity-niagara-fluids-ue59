#pragma once

#include "CoreMinimal.h"

namespace VFXForgeDisplayText
{
inline bool LooksCorrupted(const FString& Text)
{
	// UTF-8 continuation bytes decoded through Latin-1 or the Windows-1252
	// punctuation table. '?' can replace undefined bytes on a lossy hop.
	const auto IsMisdecodedByte = [](TCHAR C)
	{
		return (C >= 0x80 && C <= 0xBF) || C == TEXT('?')
			|| (C >= 0x2013 && C <= 0x203A)
			|| C == 0x0160 || C == 0x0161 || C == 0x0178 || C == 0x017D || C == 0x017E
			|| C == 0x0152 || C == 0x0153 || C == 0x0192 || C == 0x02C6 || C == 0x02DC
			|| C == 0x20AC || C == 0x2122;
	};
	int32 BrokenTriplets = 0;
	for (int32 I = 0; I < Text.Len(); ++I)
	{
		const TCHAR C = Text[I];
		if (C == 0xFFFD || (C >= 0x80 && C <= 0x9F))
		{
			return true;
		}
		if (I + 2 < Text.Len() && C >= 0xE0 && C <= 0xEF
			&& IsMisdecodedByte(Text[I + 1]) && IsMisdecodedByte(Text[I + 2]))
		{
			if (++BrokenTriplets >= 2)
			{
				return true;
			}
			I += 2;
		}
	}
	return false;
}
}
