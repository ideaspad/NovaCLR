using System;
using System.Text.Unicode;

public static class Encoding24Cases
{
    private static int Mix(int seed, UnicodeRange range)
    {
        return unchecked((seed * 31 + range.FirstCodePoint) * 31 + range.Length);
    }

    public static int DynamicRange(int x)
    {
        int start = x & 65535;
        return Mix(x, new UnicodeRange(start, 65536 - start));
    }

    public static int InclusiveRange(int x)
    {
        return Mix(x, UnicodeRange.Create((char)(x & 32767), (char)(32768 | x)));
    }

    public static int EmptyRange(int x)
    {
        return Mix(x, new UnicodeRange(x & 65535, 0));
    }

    public static int Identity(int x)
    {
        var block = UnicodeRanges.BasicLatin;
        var first = UnicodeRange.Create((char)0, (char)127);
        var second = new UnicodeRange(0, 128);
        if (block != UnicodeRanges.BasicLatin || block == UnicodeRanges.All) return x + 1;
        if (first == second || second == block || first == block) return x + 2;
        if (first == UnicodeRange.Create((char)0, (char)127)) return x + 3;
        if (second == new UnicodeRange(0, 128)) return x + 4;
        return x + 5;
    }

    public static int CheckStart(int x)
    {
        try { return Mix(x, new UnicodeRange(x, 0)); }
        catch (ArgumentOutOfRangeException) { return x ^ 51; }
    }

    public static int CheckLength(int x)
    {
        try { return Mix(x, new UnicodeRange(65535, x)); }
        catch (ArgumentOutOfRangeException) { return x ^ 52; }
    }

    public static int CheckEnd(int x)
    {
        try { return Mix(x, UnicodeRange.Create((char)(x & 65535), (char)0)); }
        catch (ArgumentOutOfRangeException) { return x ^ 53; }
    }

    public static int CheckNull(int x)
    {
        UnicodeRange value = x < 0 ? null : UnicodeRanges.None;
        try { return value.Length ^ x; }
        catch (NullReferenceException) { return x ^ 54; }
    }

    public static int Blocks00(int x)
    {
        x = Mix(x, UnicodeRanges.All);
        x = Mix(x, UnicodeRanges.AlphabeticPresentationForms);
        x = Mix(x, UnicodeRanges.Arabic);
        x = Mix(x, UnicodeRanges.ArabicExtendedA);
        x = Mix(x, UnicodeRanges.ArabicExtendedB);
        x = Mix(x, UnicodeRanges.ArabicPresentationFormsA);
        x = Mix(x, UnicodeRanges.ArabicPresentationFormsB);
        x = Mix(x, UnicodeRanges.ArabicSupplement);
        x = Mix(x, UnicodeRanges.Armenian);
        x = Mix(x, UnicodeRanges.Arrows);
        return x;
    }

    public static int Blocks01(int x)
    {
        x = Mix(x, UnicodeRanges.Balinese);
        x = Mix(x, UnicodeRanges.Bamum);
        x = Mix(x, UnicodeRanges.BasicLatin);
        x = Mix(x, UnicodeRanges.Batak);
        x = Mix(x, UnicodeRanges.Bengali);
        x = Mix(x, UnicodeRanges.BlockElements);
        x = Mix(x, UnicodeRanges.Bopomofo);
        x = Mix(x, UnicodeRanges.BopomofoExtended);
        x = Mix(x, UnicodeRanges.BoxDrawing);
        x = Mix(x, UnicodeRanges.BraillePatterns);
        return x;
    }

    public static int Blocks02(int x)
    {
        x = Mix(x, UnicodeRanges.Buginese);
        x = Mix(x, UnicodeRanges.Buhid);
        x = Mix(x, UnicodeRanges.Cham);
        x = Mix(x, UnicodeRanges.Cherokee);
        x = Mix(x, UnicodeRanges.CherokeeSupplement);
        x = Mix(x, UnicodeRanges.CjkCompatibility);
        x = Mix(x, UnicodeRanges.CjkCompatibilityForms);
        x = Mix(x, UnicodeRanges.CjkCompatibilityIdeographs);
        x = Mix(x, UnicodeRanges.CjkRadicalsSupplement);
        x = Mix(x, UnicodeRanges.CjkStrokes);
        return x;
    }

    public static int Blocks03(int x)
    {
        x = Mix(x, UnicodeRanges.CjkSymbolsandPunctuation);
        x = Mix(x, UnicodeRanges.CjkUnifiedIdeographs);
        x = Mix(x, UnicodeRanges.CjkUnifiedIdeographsExtensionA);
        x = Mix(x, UnicodeRanges.CombiningDiacriticalMarks);
        x = Mix(x, UnicodeRanges.CombiningDiacriticalMarksExtended);
        x = Mix(x, UnicodeRanges.CombiningDiacriticalMarksSupplement);
        x = Mix(x, UnicodeRanges.CombiningDiacriticalMarksforSymbols);
        x = Mix(x, UnicodeRanges.CombiningHalfMarks);
        x = Mix(x, UnicodeRanges.CommonIndicNumberForms);
        x = Mix(x, UnicodeRanges.ControlPictures);
        return x;
    }

    public static int Blocks04(int x)
    {
        x = Mix(x, UnicodeRanges.Coptic);
        x = Mix(x, UnicodeRanges.CurrencySymbols);
        x = Mix(x, UnicodeRanges.Cyrillic);
        x = Mix(x, UnicodeRanges.CyrillicExtendedA);
        x = Mix(x, UnicodeRanges.CyrillicExtendedB);
        x = Mix(x, UnicodeRanges.CyrillicExtendedC);
        x = Mix(x, UnicodeRanges.CyrillicSupplement);
        x = Mix(x, UnicodeRanges.Devanagari);
        x = Mix(x, UnicodeRanges.DevanagariExtended);
        x = Mix(x, UnicodeRanges.Dingbats);
        return x;
    }

    public static int Blocks05(int x)
    {
        x = Mix(x, UnicodeRanges.EnclosedAlphanumerics);
        x = Mix(x, UnicodeRanges.EnclosedCjkLettersandMonths);
        x = Mix(x, UnicodeRanges.Ethiopic);
        x = Mix(x, UnicodeRanges.EthiopicExtended);
        x = Mix(x, UnicodeRanges.EthiopicExtendedA);
        x = Mix(x, UnicodeRanges.EthiopicSupplement);
        x = Mix(x, UnicodeRanges.GeneralPunctuation);
        x = Mix(x, UnicodeRanges.GeometricShapes);
        x = Mix(x, UnicodeRanges.Georgian);
        x = Mix(x, UnicodeRanges.GeorgianExtended);
        return x;
    }

    public static int Blocks06(int x)
    {
        x = Mix(x, UnicodeRanges.GeorgianSupplement);
        x = Mix(x, UnicodeRanges.Glagolitic);
        x = Mix(x, UnicodeRanges.GreekExtended);
        x = Mix(x, UnicodeRanges.GreekandCoptic);
        x = Mix(x, UnicodeRanges.Gujarati);
        x = Mix(x, UnicodeRanges.Gurmukhi);
        x = Mix(x, UnicodeRanges.HalfwidthandFullwidthForms);
        x = Mix(x, UnicodeRanges.HangulCompatibilityJamo);
        x = Mix(x, UnicodeRanges.HangulJamo);
        x = Mix(x, UnicodeRanges.HangulJamoExtendedA);
        return x;
    }

    public static int Blocks07(int x)
    {
        x = Mix(x, UnicodeRanges.HangulJamoExtendedB);
        x = Mix(x, UnicodeRanges.HangulSyllables);
        x = Mix(x, UnicodeRanges.Hanunoo);
        x = Mix(x, UnicodeRanges.Hebrew);
        x = Mix(x, UnicodeRanges.Hiragana);
        x = Mix(x, UnicodeRanges.IdeographicDescriptionCharacters);
        x = Mix(x, UnicodeRanges.IpaExtensions);
        x = Mix(x, UnicodeRanges.Javanese);
        x = Mix(x, UnicodeRanges.Kanbun);
        x = Mix(x, UnicodeRanges.KangxiRadicals);
        return x;
    }

    public static int Blocks08(int x)
    {
        x = Mix(x, UnicodeRanges.Kannada);
        x = Mix(x, UnicodeRanges.Katakana);
        x = Mix(x, UnicodeRanges.KatakanaPhoneticExtensions);
        x = Mix(x, UnicodeRanges.KayahLi);
        x = Mix(x, UnicodeRanges.Khmer);
        x = Mix(x, UnicodeRanges.KhmerSymbols);
        x = Mix(x, UnicodeRanges.Lao);
        x = Mix(x, UnicodeRanges.Latin1Supplement);
        x = Mix(x, UnicodeRanges.LatinExtendedA);
        x = Mix(x, UnicodeRanges.LatinExtendedAdditional);
        return x;
    }

    public static int Blocks09(int x)
    {
        x = Mix(x, UnicodeRanges.LatinExtendedB);
        x = Mix(x, UnicodeRanges.LatinExtendedC);
        x = Mix(x, UnicodeRanges.LatinExtendedD);
        x = Mix(x, UnicodeRanges.LatinExtendedE);
        x = Mix(x, UnicodeRanges.Lepcha);
        x = Mix(x, UnicodeRanges.LetterlikeSymbols);
        x = Mix(x, UnicodeRanges.Limbu);
        x = Mix(x, UnicodeRanges.Lisu);
        x = Mix(x, UnicodeRanges.Malayalam);
        x = Mix(x, UnicodeRanges.Mandaic);
        return x;
    }

    public static int Blocks10(int x)
    {
        x = Mix(x, UnicodeRanges.MathematicalOperators);
        x = Mix(x, UnicodeRanges.MeeteiMayek);
        x = Mix(x, UnicodeRanges.MeeteiMayekExtensions);
        x = Mix(x, UnicodeRanges.MiscellaneousMathematicalSymbolsA);
        x = Mix(x, UnicodeRanges.MiscellaneousMathematicalSymbolsB);
        x = Mix(x, UnicodeRanges.MiscellaneousSymbols);
        x = Mix(x, UnicodeRanges.MiscellaneousSymbolsandArrows);
        x = Mix(x, UnicodeRanges.MiscellaneousTechnical);
        x = Mix(x, UnicodeRanges.ModifierToneLetters);
        x = Mix(x, UnicodeRanges.Mongolian);
        return x;
    }

    public static int Blocks11(int x)
    {
        x = Mix(x, UnicodeRanges.Myanmar);
        x = Mix(x, UnicodeRanges.MyanmarExtendedA);
        x = Mix(x, UnicodeRanges.MyanmarExtendedB);
        x = Mix(x, UnicodeRanges.NKo);
        x = Mix(x, UnicodeRanges.NewTaiLue);
        x = Mix(x, UnicodeRanges.None);
        x = Mix(x, UnicodeRanges.NumberForms);
        x = Mix(x, UnicodeRanges.Ogham);
        x = Mix(x, UnicodeRanges.OlChiki);
        x = Mix(x, UnicodeRanges.OpticalCharacterRecognition);
        return x;
    }

    public static int Blocks12(int x)
    {
        x = Mix(x, UnicodeRanges.Oriya);
        x = Mix(x, UnicodeRanges.Phagspa);
        x = Mix(x, UnicodeRanges.PhoneticExtensions);
        x = Mix(x, UnicodeRanges.PhoneticExtensionsSupplement);
        x = Mix(x, UnicodeRanges.Rejang);
        x = Mix(x, UnicodeRanges.Runic);
        x = Mix(x, UnicodeRanges.Samaritan);
        x = Mix(x, UnicodeRanges.Saurashtra);
        x = Mix(x, UnicodeRanges.Sinhala);
        x = Mix(x, UnicodeRanges.SmallFormVariants);
        return x;
    }

    public static int Blocks13(int x)
    {
        x = Mix(x, UnicodeRanges.SpacingModifierLetters);
        x = Mix(x, UnicodeRanges.Specials);
        x = Mix(x, UnicodeRanges.Sundanese);
        x = Mix(x, UnicodeRanges.SundaneseSupplement);
        x = Mix(x, UnicodeRanges.SuperscriptsandSubscripts);
        x = Mix(x, UnicodeRanges.SupplementalArrowsA);
        x = Mix(x, UnicodeRanges.SupplementalArrowsB);
        x = Mix(x, UnicodeRanges.SupplementalMathematicalOperators);
        x = Mix(x, UnicodeRanges.SupplementalPunctuation);
        x = Mix(x, UnicodeRanges.SylotiNagri);
        return x;
    }

    public static int Blocks14(int x)
    {
        x = Mix(x, UnicodeRanges.Syriac);
        x = Mix(x, UnicodeRanges.SyriacSupplement);
        x = Mix(x, UnicodeRanges.Tagalog);
        x = Mix(x, UnicodeRanges.Tagbanwa);
        x = Mix(x, UnicodeRanges.TaiLe);
        x = Mix(x, UnicodeRanges.TaiTham);
        x = Mix(x, UnicodeRanges.TaiViet);
        x = Mix(x, UnicodeRanges.Tamil);
        x = Mix(x, UnicodeRanges.Telugu);
        x = Mix(x, UnicodeRanges.Thaana);
        return x;
    }

    public static int Blocks15(int x)
    {
        x = Mix(x, UnicodeRanges.Thai);
        x = Mix(x, UnicodeRanges.Tibetan);
        x = Mix(x, UnicodeRanges.Tifinagh);
        x = Mix(x, UnicodeRanges.UnifiedCanadianAboriginalSyllabics);
        x = Mix(x, UnicodeRanges.UnifiedCanadianAboriginalSyllabicsExtended);
        x = Mix(x, UnicodeRanges.Vai);
        x = Mix(x, UnicodeRanges.VariationSelectors);
        x = Mix(x, UnicodeRanges.VedicExtensions);
        x = Mix(x, UnicodeRanges.VerticalForms);
        x = Mix(x, UnicodeRanges.YiRadicals);
        return x;
    }

    public static int Blocks16(int x)
    {
        x = Mix(x, UnicodeRanges.YiSyllables);
        x = Mix(x, UnicodeRanges.YijingHexagramSymbols);
        return x;
    }
}
