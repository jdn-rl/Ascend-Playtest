namespace Ascend.Launcher
{
    internal static class UpdateSource
    {
        // The https folder that holds update.txt and the Setup.exe it names, ending in a slash.
        // Empty turns updates off. Only the Playtest edition has a download page (tools\Publish-Playtest.ps1
        // fills it), so a developer build is never offered an update that would replace it.
#if PLAYTEST
        public const string Address = "https://github.com/jdn-rl/Ascend-Playtest/releases/latest/download/";
#else
        public const string Address = "";
#endif

        // The public half of the key made by tools\New-UpdateKey.ps1. An update signed by any other key is refused.
        public const string Key = "<RSAKeyValue><Modulus>0N4HjL1pKBajA+V2jelR6hhWSoilzZXb8OEd3+Ae9HqS2e3f0wUwx55l/90P0TjW6eccPeTu6DMu9gbGP4gb4Yj1Hsi2A1n70X4SpjnvbreEarz9ek2yMIw0907roqTeztr5bV5cA5wtWB8BqplIJClNb9JOma1LFbp26UTNod54uXXdSXw2R1mmgkiZEsFheWkfHHPJ3FSxPtgB87Ke4H0H0R+SlqLIVpk2cH1ieei5osjMjcxCbYczE9jcI38AEMH5IELvPGwN8kejeXgbpDDu+oPy6P6hmBY4fmWzfeklTTl4jTOPxTRHtn4p2Cn1IWUCNW/6q9wSX8qy0XN8VZa155/lz6gPMRRcfgpPDg9bfpYvLGBs7N96tJpUuySMrNXLu/x6EXLqivqeImFmFLDFSeRFItTZYOqFJ4S5CNGuwoVGRPMeIuwVgXjsfvbDVAJly6C9/eZXUK/4wQVVKI8k1BA5VodYOcWG+/1Zlf7h20uMj37zRjcqPUReqnFV</Modulus><Exponent>AQAB</Exponent></RSAKeyValue>";
    }
}
