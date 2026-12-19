#pragma once
#include "CoreMinimal.h"

// A closed, deliberately bounded arithmetic language, NOT an HLSL compiler.
// Accepting it proves that names come only from declared pins/local values.
// It does not prove runtime values, shader validity, or visual quality.
namespace VFXForgeNiagaraPureHlsl
{
class FParser
{
	const FString& Code;
	int32 Offset = 0, Tokens = 0, Depth = 0;
	FString Token;
	bool Valid = true;
	TMap<FString, int32> Symbols;
	TSet<FString> Writable, Assigned;
	static bool Start(TCHAR C) { return (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || C == '_'; }
	static bool Digit(TCHAR C) { return C >= '0' && C <= '9'; }
	static int32 Type(const FString& Name)
	{
		if (Name == TEXT("float")) return 1;
		if (Name == TEXT("float2")) return 2;
		if (Name == TEXT("float3")) return 3;
		if (Name == TEXT("float4")) return 4;
		return 0;
	}
	static bool Identifier(const FString& Name)
	{
		if (Name.IsEmpty() || !Start(Name[0]) || Type(Name)) return false;
		for (TCHAR C : Name) if (!Start(C) && !Digit(C)) return false;
		return true;
	}
	void Next()
	{
		Token.Empty();
		if (!Valid || ++Tokens > 4096) { Valid = false; return; }
		while (Offset < Code.Len())
		{
			if (FChar::IsWhitespace(Code[Offset])) { ++Offset; continue; }
			if (Code.Mid(Offset, 2) == TEXT("//"))
			{ while (Offset < Code.Len() && Code[Offset] != '\n') ++Offset; continue; }
			if (Code.Mid(Offset, 2) == TEXT("/*"))
			{
				const int32 End = Code.Find(TEXT("*/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Offset + 2);
				if (End == INDEX_NONE) { Valid = false; return; }
				Offset = End + 2; continue;
			}
			break;
		}
		if (Offset == Code.Len()) return;
		const int32 Begin = Offset;
		if (Start(Code[Offset]))
		{ while (Offset < Code.Len() && (Start(Code[Offset]) || Digit(Code[Offset]))) ++Offset; }
		else if (Digit(Code[Offset]))
		{
			while (Offset < Code.Len() && Digit(Code[Offset])) ++Offset;
			if (Offset < Code.Len() && Code[Offset] == '.')
			{ ++Offset; while (Offset < Code.Len() && Digit(Code[Offset])) ++Offset; }
			if (Offset < Code.Len() && (Code[Offset] == 'f' || Code[Offset] == 'F')) ++Offset;
		}
		else
		{
			if (!FString(TEXT("+-*/=;(),.")).Contains(FString::Chr(Code[Offset]))) { Valid = false; return; }
			++Offset;
		}
		Token = Code.Mid(Begin, Offset - Begin);
	}
	bool Eat(const TCHAR* Expected)
	{ if (!Valid || Token != Expected) { Valid = false; return false; } Next(); return Valid; }
	static int32 IntrinsicKind(const FString& Name)
	{
		// 1 = unary componentwise (w -> w)
		if (Name == TEXT("sin") || Name == TEXT("cos") || Name == TEXT("tan")
			|| Name == TEXT("asin") || Name == TEXT("acos") || Name == TEXT("atan")
			|| Name == TEXT("sinh") || Name == TEXT("cosh") || Name == TEXT("tanh")
			|| Name == TEXT("sqrt") || Name == TEXT("rsqrt")
			|| Name == TEXT("exp") || Name == TEXT("exp2") || Name == TEXT("log") || Name == TEXT("log2")
			|| Name == TEXT("abs") || Name == TEXT("sign")
			|| Name == TEXT("floor") || Name == TEXT("ceil") || Name == TEXT("round") || Name == TEXT("trunc")
			|| Name == TEXT("frac") || Name == TEXT("saturate")
			|| Name == TEXT("radians") || Name == TEXT("degrees"))
		{
			return 1;
		}
		// 2 = length(v) (w in 1..4 -> 1)
		if (Name == TEXT("length")) return 2;
		// 3 = normalize(v) (w in 1..4 -> w)
		if (Name == TEXT("normalize")) return 3;
		// 4 = binary componentwise (Combine(a,b) -> w)
		if (Name == TEXT("atan2") || Name == TEXT("pow") || Name == TEXT("fmod")
			|| Name == TEXT("min") || Name == TEXT("max") || Name == TEXT("step"))
		{
			return 4;
		}
		// 5 = binary scalar reduction dot/distance (a == b in 1..4 -> 1)
		if (Name == TEXT("dot") || Name == TEXT("distance")) return 5;
		// 6 = cross(a, b) (a == 3 && b == 3 -> 3)
		if (Name == TEXT("cross")) return 6;
		// 7 = reflect(i, n) (a == b in 2..4 -> a)
		if (Name == TEXT("reflect")) return 7;
		// 8 = ternary componentwise clamp/lerp/smoothstep (Combine(Combine(a,b),c) -> w)
		if (Name == TEXT("clamp") || Name == TEXT("lerp") || Name == TEXT("smoothstep")) return 8;
		return 0;
	}
	int32 Primary()
	{
		if (!Valid || ++Depth > 64) { Valid = false; --Depth; return 0; }
		int32 Width = 0;
		if (Token == TEXT("+") || Token == TEXT("-")) { Next(); Width = Primary(); }
		else if (Token == TEXT("(")) { Next(); Width = Expression(); Eat(TEXT(")")); }
		else if (!Token.IsEmpty() && Digit(Token[0]))
		{
			FString Number = Token;
			if (Number.EndsWith(TEXT("f"), ESearchCase::IgnoreCase)) Number.LeftChopInline(1);
			double Value = 0;
			if (!LexTryParseString(Value, *Number) || !FMath::IsFinite(Value)) Valid = false;
			Width = 1; Next();
		}
		else if (const int32 Constructor = Type(Token))
		{
			Next(); Eat(TEXT("(")); int32 Components = 0, Count = 0;
			do { if (Count++) Eat(TEXT(",")); Components += Expression(); } while (Valid && Token == TEXT(","));
			Eat(TEXT(")"));
			if (!(Components == Constructor || (Count == 1 && Components == 1))) Valid = false;
			Width = Constructor;
		}
		else if (const int32 IKind = (!Symbols.Contains(Token) ? IntrinsicKind(Token) : 0))
		{
			Next(); Eat(TEXT("("));
			TArray<int32> ArgWidths;
			if (Valid && Token != TEXT(")"))
			{
				int32 ArgIdx = 0;
				do { if (ArgIdx++) Eat(TEXT(",")); ArgWidths.Add(Expression()); } while (Valid && Token == TEXT(","));
			}
			Eat(TEXT(")"));
			if (Valid)
			{
				if (IKind == 1 && ArgWidths.Num() == 1 && ArgWidths[0] >= 1 && ArgWidths[0] <= 4)
					Width = ArgWidths[0];
				else if (IKind == 2 && ArgWidths.Num() == 1 && ArgWidths[0] >= 1 && ArgWidths[0] <= 4)
					Width = 1;
				else if (IKind == 3 && ArgWidths.Num() == 1 && ArgWidths[0] >= 1 && ArgWidths[0] <= 4)
					Width = ArgWidths[0];
				else if (IKind == 4 && ArgWidths.Num() == 2)
					Width = Combine(ArgWidths[0], ArgWidths[1]);
				else if (IKind == 5 && ArgWidths.Num() == 2 && ArgWidths[0] == ArgWidths[1] && ArgWidths[0] >= 1 && ArgWidths[0] <= 4)
					Width = 1;
				else if (IKind == 6 && ArgWidths.Num() == 2 && ArgWidths[0] == 3 && ArgWidths[1] == 3)
					Width = 3;
				else if (IKind == 7 && ArgWidths.Num() == 2 && ArgWidths[0] == ArgWidths[1] && ArgWidths[0] >= 2 && ArgWidths[0] <= 4)
					Width = ArgWidths[0];
				else if (IKind == 8 && ArgWidths.Num() == 3)
					Width = Combine(Combine(ArgWidths[0], ArgWidths[1]), ArgWidths[2]);
				if (Width <= 0) Valid = false;
			}
		}
		else
		{
			const int32* Found = Symbols.Find(Token);
			if (!Found || !Assigned.Contains(Token)) Valid = false;
			else Width = *Found;
			Next();
		}
		if (Valid && Token == TEXT("."))
		{
			Next(); const FString Swizzle = Token;
			bool XY = true, RG = true;
			if (Swizzle.IsEmpty() || Swizzle.Len() > 4) Valid = false;
			for (TCHAR C : Swizzle)
			{
				const int32 X = FString(TEXT("xyzw")).Find(FString::Chr(C), ESearchCase::CaseSensitive);
				const int32 R = FString(TEXT("rgba")).Find(FString::Chr(C), ESearchCase::CaseSensitive);
				XY &= X != INDEX_NONE && X < Width;
				RG &= R != INDEX_NONE && R < Width;
			}
			if (!XY && !RG) Valid = false;
			Width = Swizzle.Len(); Next();
		}
		--Depth; return Valid ? Width : 0;
	}
	static int32 Combine(int32 A, int32 B)
	{ return A == B ? A : A == 1 ? B : B == 1 ? A : 0; }
	int32 Product()
	{
		int32 Width = Primary();
		while (Valid && (Token == TEXT("*") || Token == TEXT("/")))
		{ Next(); Width = Combine(Width, Primary()); if (!Width) Valid = false; }
		return Width;
	}
	int32 Expression()
	{
		int32 Width = Product();
		while (Valid && (Token == TEXT("+") || Token == TEXT("-")))
		{ Next(); Width = Combine(Width, Product()); if (!Width) Valid = false; }
		return Width;
	}
public:
	explicit FParser(const FString& InCode) : Code(InCode) {}
	bool Check(const TMap<FString, int32>& Inputs, const TMap<FString, int32>& Outputs)
	{
		if (Code.Len() > 65536 || Code.IsEmpty() || Outputs.IsEmpty() || Inputs.Num() + Outputs.Num() > 64) return false;
		for (const auto& Pair : Inputs)
		{
			if (!Identifier(Pair.Key) || Pair.Value < 1 || Pair.Value > 4) return false;
			Symbols.Add(Pair.Key, Pair.Value); Assigned.Add(Pair.Key);
		}
		for (const auto& Pair : Outputs)
		{
			if (!Identifier(Pair.Key) || Symbols.Contains(Pair.Key) || Pair.Value < 1 || Pair.Value > 4) return false;
			Symbols.Add(Pair.Key, Pair.Value); Writable.Add(Pair.Key);
		}
		Next(); int32 Statements = 0;
		while (Valid && !Token.IsEmpty())
		{
			if (++Statements > 256) return false;
			const int32 Declaration = Type(Token);
			if (Declaration) Next();
			const FString Name = Token;
			if (!Identifier(Name)) return false;
			if (Declaration)
			{ if (Symbols.Contains(Name)) return false; Symbols.Add(Name, Declaration); Writable.Add(Name); }
			if (!Writable.Contains(Name)) return false;
			Next(); Eat(TEXT("=")); const int32 Width = Expression();
			const int32* Target = Symbols.Find(Name);
			if (!Valid || !Target || (Width != *Target && Width != 1)) return false;
			Eat(TEXT(";")); Assigned.Add(Name);
		}
		for (const auto& Pair : Outputs) if (!Assigned.Contains(Pair.Key)) return false;
		return Valid && Statements > 0;
	}
};
inline bool Check(const FString& Code, const TMap<FString, int32>& Inputs, const TMap<FString, int32>& Outputs)
{ return FParser(Code).Check(Inputs, Outputs); }
}
