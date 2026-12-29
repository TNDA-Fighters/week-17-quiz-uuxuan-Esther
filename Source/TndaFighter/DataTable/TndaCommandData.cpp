// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "DataTable/TndaCommandData.h"

bool TndaCommandData::ParseInteger(const FString& Text, int32& OutValue, bool bCanonicalId)
{
	// 1. 先排除空字串與只有正負號的輸入；不裁切空白，讓來源格式錯誤能被完整保留下來檢查。
	OutValue = 0;
	if (Text.IsEmpty())
	{
		return false;
	}
	int32 Index = Text[0] == TCHAR('-') || Text[0] == TCHAR('+') ? 1 : 0;
	if (Index == Text.Len())
	{
		return false;
	}
	// 2. 逐字限制為 ASCII 十進位數字，避免底層轉換接受前置空白、部分數值或其他進位寫法。
	for (; Index < Text.Len(); ++Index)
	{
		if (Text[Index] < TCHAR('0') || Text[Index] > TCHAR('9'))
		{
			return false;
		}
	}
	// 3. 以較寬的 int64 接住轉換結果，再檢查完整消耗與 int32 上下界，通過後才縮窄型別。
	TCHAR* End = nullptr;
	const int64 Value = FCString::Strtoi64(*Text, &End, 10);
	if (*End != TCHAR('\0') || Value < MIN_int32 || Value > MAX_int32)
	{
		return false;
	}
	// 4. ID 必須能轉回完全相同的字串，因此 01、+1、-0 都不合法；Priority 不要求這項格式。
	// 格式比對可能在 OutValue 已寫入後回傳 false，呼叫端仍須以回傳值決定能否使用結果。
	OutValue = static_cast<int32>(Value);
	return !bCanonicalId || FString::FromInt(OutValue) == Text;
}

bool TndaCommandData::ParseKeys(const FString& Text, FName& OutAttack, int32& OutDirection, FString& OutKeys)
{
	// 1. 清除前次解析結果；Direction=0 代表招式不要求方向，並非數字鍵 0。
	OutAttack = NAME_None;
	OutDirection = 0;
	OutKeys.Reset();
	TArray<FString> Tokens;
	// 保留空 token，讓 X, 或 6,,X 仍會被拒絕；只容許作者在各 token 前後加入空白。
	Text.ParseIntoArray(Tokens, TEXT(","), false);
	for (FString& Token : Tokens)
	{
		Token.TrimStartAndEndInline();
	}
	// 2. 語法限定「攻擊」或「方向,攻擊」。先驗數量再讀 Last，空輸入不會存取不存在的元素；
	// 攻擊大小寫在 FString 階段明確檢查，不能交由後續 FName 比對放寬規則。
	if (Tokens.Num() < 1 || Tokens.Num() > 2 || (!Tokens.Last().Equals(TEXT("X"), ESearchCase::CaseSensitive) && !Tokens.Last().Equals(TEXT("Y"), ESearchCase::CaseSensitive)))
	{
		return false;
	}
	// 3. 組合只接受一個方向；斜向輸入可同時符合多列，但單列不能寫成 6,8,X。
	if (Tokens.Num() == 2)
	{
		if (Tokens[0] != TEXT("4") && Tokens[0] != TEXT("6") && Tokens[0] != TEXT("8") && Tokens[0] != TEXT("2"))
		{
			return false;
		}
		OutDirection = FCString::Atoi(*Tokens[0]);
	}
	// 4. 全部語法通過後才輸出攻擊與標準 Keys；重新 Join 只移除 token 外圍空白，不重排條件。
	OutAttack = FName(*Tokens.Last());
	OutKeys = FString::Join(Tokens, TEXT(","));
	return true;
}

bool TndaCommandData::IsMontageShortName(const FString& Text)
{
	// Reader 會把短名同時代入 package 名與 asset 名，因此必須有內容，且不可夾帶路徑語法。
	if (Text.IsEmpty())
	{
		return false;
	}
	// 僅檢查本專案允許的短名字元；是否存在且確實為 AnimMontage，交由 Reader 的載入步驟確認。
	for (const TCHAR Character : Text)
	{
		if (!((Character >= TCHAR('A') && Character <= TCHAR('Z')) || (Character >= TCHAR('a') && Character <= TCHAR('z'))
			|| (Character >= TCHAR('0') && Character <= TCHAR('9')) || Character == TCHAR('_')))
		{
			return false;
		}
	}
	return true;
}

namespace
{
	// token 原文與 FName 分開保存：非 Editor 建置的 FName 不保留大小寫，FName("head").ToString() 可能回傳引擎先登記的「Head」，
	// 若拿 ToString() 做大小寫敏感比對，打包版會把合法 CSV 判成錯誤（Editor 有 case-preserving 所以不會察覺）。
	const TCHAR* const HitboxNameTexts[] = { TEXT("hand_r"), TEXT("hand_l"), TEXT("foot_r") };
	const TCHAR* const HurtboxNameTexts[] = { TEXT("head"), TEXT("pelvis"), TEXT("calf_l"), TEXT("calf_r") };

	/** 以原文做大小寫敏感比對，找到時回傳同索引的 FName；找不到回傳 INDEX_NONE。 */
	int32 FindNameIndex(TConstArrayView<const TCHAR* const> Texts, const FString& Token)
	{
		for (int32 Index = 0; Index < Texts.Num(); ++Index)
		{
			if (Token.Equals(Texts[Index], ESearchCase::CaseSensitive))
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}
}

TConstArrayView<FName> TndaCommandData::HitboxNames()
{
	// 骨骼名即 token；順序固定且與 HitboxNameTexts 一一對應，供角色建立元件與 Debug 輸出時有穩定的走訪順序。
	static const FName Names[] = { FName(HitboxNameTexts[0]), FName(HitboxNameTexts[1]), FName(HitboxNameTexts[2]) };
	return Names;
}

TConstArrayView<FName> TndaCommandData::HurtboxNames()
{
	static const FName Names[] = { FName(HurtboxNameTexts[0]), FName(HurtboxNameTexts[1]), FName(HurtboxNameTexts[2]), FName(HurtboxNameTexts[3]) };
	return Names;
}

bool TndaCommandData::ParseHitbox(const FString& Text, FName& OutHitbox)
{
	// 只容許作者在 token 前後加入空白；大小寫在 FString 階段以原文明確比對，不能交由 FName 的不分大小寫比對放寬規則。
	OutHitbox = NAME_None;
	const int32 Index = FindNameIndex(HitboxNameTexts, Text.TrimStartAndEnd());
	if (Index == INDEX_NONE)
	{
		return false;
	}
	OutHitbox = HitboxNames()[Index];
	return true;
}

bool TndaCommandData::ParseHurtboxes(const FString& Text, TArray<FName>& OutHurtboxes)
{
	// 1. 保留空 token，讓 "head," 或 ",pelvis" 仍被拒絕；清單本身也不可為空，否則該招永遠不會命中。
	OutHurtboxes.Reset();
	TArray<FString> Tokens;
	Text.ParseIntoArray(Tokens, TEXT(","), false);
	if (Tokens.IsEmpty())
	{
		return false;
	}
	// 2. 每個 token 都必須是四者之一且不重複；任何一個非法就整欄失敗，不自動修復或去重。
	for (FString& Token : Tokens)
	{
		Token.TrimStartAndEndInline();
		const int32 Index = FindNameIndex(HurtboxNameTexts, Token);
		if (Index == INDEX_NONE || OutHurtboxes.Contains(HurtboxNames()[Index]))
		{
			OutHurtboxes.Reset();
			return false;
		}
		OutHurtboxes.Add(HurtboxNames()[Index]);
	}
	return true;
}

bool TndaCommandData::ParseLinks(const FString& Text, TArray<int32>& OutLinks)
{
	OutLinks.Reset();
	if (Text.TrimStartAndEnd().IsEmpty()) { return true; }
	TArray<FString> Tokens;
	// 保留空 token，避免把 3,,2 或尾隨逗號默默修成合法清單。
	Text.ParseIntoArray(Tokens, TEXT(","), false);
	for (const FString& Token : Tokens)
	{
		int32 Id = 0;
		if (!ParseInteger(Token.TrimStartAndEnd(), Id, true) || OutLinks.Contains(Id))
		{
			OutLinks.Reset();
			return false;
		}
		OutLinks.Add(Id);
	}
	return true;
}

bool TndaCommandData::ParseOpener(const FString& Text, bool& bOutOpener)
{
	const FString Token = Text.TrimStartAndEnd();
	// 空白代表沿用 Week 06～10 的既有 Row：未標示的招式全部可起手，舊資料不必逐列補值。
	bOutOpener = Token.IsEmpty() || Token.Equals(TEXT("TRUE"), ESearchCase::CaseSensitive);
	if (bOutOpener || Token.Equals(TEXT("FALSE"), ESearchCase::CaseSensitive)) { return true; }
	bOutOpener = false;
	return false;
}

bool TndaCommandData::ParseFaceOpponentOnEnd(const FString& Text, bool& bOutFace)
{
	const FString Token = Text.TrimStartAndEnd();
	// 預設關閉：空白代表沿用既有收招行為，只有明確寫 TRUE 的招式才瞬間轉向。
	bOutFace = Token.Equals(TEXT("TRUE"), ESearchCase::CaseSensitive);
	if (bOutFace || Token.IsEmpty() || Token.Equals(TEXT("FALSE"), ESearchCase::CaseSensitive)) { return true; }
	bOutFace = false;
	return false;
}
