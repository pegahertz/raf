# Raf

**FL Studio için eksiksiz bir patch ve modülasyon ekosistemi.** Windows VST®3, 64-bit. Sonsuza kadar ücretsiz, açık kaynak, AGPLv3 lisanslı.

![Raf, koyu tema](docs/assets/raf-dark.png)

| Açık renkli FL teması | Pro EQ, büyük düzenleyici | Gam kilitli Spectral FX |
|---|---|---|
| ![Açık renkli FL Studio temasıyla Raf](docs/assets/raf-light.png) | ![Pro EQ büyük düzenleyici](docs/assets/raf-proeq.png) | ![Spectral FX büyük düzenleyici](docs/assets/raf-spectral.png) |

Raf en çok yedi efekt lane'ini seri ya da paralel çalıştırır, sesi 3-4 frekans bandına ya da Mid ve Side'a ayırır. 34 dahili modülü vardır, kendi VST3 efektlerini de yanlarına yükler. Sekiz macro ve 24'e kadar modülatör neredeyse her knob'u hareket ettirebilir. 34 modülün 26'sı hiç gecikme eklemez.

Sürüm 2.7.1 · [Web sitesi](https://pegahertz.github.io/raf/) · [İndir](https://github.com/pegahertz/raf/releases/latest) · [Kullanım kılavuzu (İngilizce)](https://pegahertz.github.io/raf/manual.html) · [English](README.md)

## FL Studio'da ne yapar

- **Yönlendirme.** Seri ya da paralel lane'ler, 3-4 bantlı Multiband (minimum ya da doğrusal fazlı), Mid/Side. Paralel yolların gecikmesi hizalanır.
- **Kendi VST3 efektlerin rack'in içinde.** Raf'ın penceresinde ya da ayrı pencerede açılırlar, knob'ları karta alınabilir. Açılışta plugin taraması yapılmaz: bir plugin ancak sen seçince yüklenir.
- **FL'in kendi otomasyonu.** Macro'lar, Dry/Wet, Output ve lane kontrolleri FL parametresidir. Knob'a sağ tıklayınca FL'in kendi menüsü (Create automation clip, Link to controller...) gelir. 16 Host Param diğer knob'ları da FL'e açar.
- **FL temasıyla eşleşme.** Raf renklerini kullandığın FL Studio temasından ya da bir `.flstheme` dosyasından alabilir.
- **Klavye.** Odak Raf'tayken Space FL'i başlatır ve durdurur. Ctrl+Z ve Ctrl+Y Raf'ta geri alır ve yineler.
- **Modülasyon.** Şekli çizilebilen LFO, Envelope, Follower, Step Seq, Pitch Tracker ve MIDI. Hedefler: modüllerin ve yüklenen VST3 efektlerin knob'ları, lane'lerin Gain, Pan ve Mix'i, Multiband bölme noktaları, Dry/Wet, Output ve modülatörlerin kendileri.
- **Düşük gecikme.** 48 kHz'de ölçüldü: 26 modül 0 sample ekler; Drive, Filter ve Ladder Filter 6, Time Shaper ve Time / Tape 40, Limiter 87 sample (1,8 ms, True Peak dahil). Flanger'daki Thru-Zero isteğe bağlıdır ve 96 sample ekler. Yalnızca Spectral FX (43 ms) ve Pitch Shifter'ın Poly modları (150 ms) yavaştır; Classic modu gecikmesizdir. Pro EQ ve Multiband'deki Linear Phase isteğe bağlıdır.
- **Live modu.** Çalarken ve kayıt alırken tek düğme: Pitch Shifter Classic'e, doğrusal faz minimum faza geçer, Spectral FX ve Protect devreden çıkar. 248 ms gecikmeli bir rack 0,1 ms ile çalar. Hiçbir ayar değişmez, FL render alırken tam kaliteli motorlar çalışır.
- **Fareyle rahat Pro EQ.** Eğriyi tutup çekince yeni bant çıkar, çift tıklamadan önce ne ekleneceği görünür, Range düğümün yanından sürüklenir. Dinamik bantlar sidechain'e göre kısar (Full ya da Band); sidechain spektrumda ayrı bir çizgidir. Auto Release kısa bir vuruştan sonra 30 ms içinde toparlar, uzun bölümlerden sonra daha yavaş bırakır.
- **Dinleme.** Her modülde ve çıkışta gecikmesi hizalı Delta, tek basışlık ses şiddeti eşitleme (Match), korelasyon göstergeli osiloskop, iki macro için X/Y pad.
- **Fuse.** Zincirin en sonunda her zaman açık duran koruma: NaN/Inf örnekleri susturur, çıkışı +18 dBFS'in altında tutar. +15 dBFS'in altında tek bir biti bile değiştirmez.

## Kurulum

Raf, Windows 11'de FL Studio 2026 ile denendi. macOS, Linux ve VST2 sürümü yoktur.

**Kurulum programı**

1. FL Studio'yu kapat, `Raf-Setup.exe` dosyasını çalıştır. `Raf.vst3`'ü `C:\Program Files\Common Files\VST3` içine kopyalar.
2. Kurulum programının dijital imzası yok, bu yüzden Windows SmartScreen bilinmeyen yayıncı uyarısı verir. **Ek bilgi > Yine de çalıştır** seçeneğini kullan. Önce dosyayı denetlemek istersen SHA-256 değerini sürüm sayfasındaki `SHA256SUMS.txt` ile karşılaştır:

   ```powershell
   Get-FileHash .\Raf-Setup.exe -Algorithm SHA256
   ```

3. FL Studio'da **Options > Manage plugins > Find installed plugins**. Raf efektlerin arasında görünür.

**Kurulumsuz**

`Raf-VST3.zip`'i aç. `Raf.vst3` klasörünün tamamını `C:\Program Files\Common Files\VST3` içine kopyala ya da aynı işi yapan `install.ps1`'i çalıştır (yönetici onayı ister).

Kaldırmak için Windows Ayarları'ndan sil ya da `Raf.vst3` klasörünü kaldır. Patch'lerin `%APPDATA%\Raf` içinde kalır.

## Patch'ler

Raf 24 hazır patch ve boş bir Init ile gelir.

Patch ya da indirdiğin bir paketi eklemek için patch adına (**Patch Browser**), sonra **Open folder**'a tıkla ve `.rafpatch` dosyalarını `User` içine kopyala. Alt klasörler de okunur. Listede görünen kategori klasörden değil, patch'in içinden gelir. `.rafpatch` düz XML'dir ve rack'in tamamını taşır.

## Modüller ve nasıl çalıştıkları

| Modül | Yöntem | Oversampling / aliasing önleme | Bilinen sınır |
|---|---|---|---|
| Filter | SVF 12-24 dB, ZDF ladder, 3 bantlı formant; önünde tanh drive | Drive: 2x, render'da 4x, ADAA | Ladder tipi 1x'te doyar; yüksek drive için Ladder Filter'ı kullan |
| Ladder Filter | 4 kutuplu ZDF ladder, her kademede tanh, sample başına iki geçişte çözülür. Reso sonuna kadar açıkken temiz bir sinüs üretir | Filtrenin tamamı 2x, render'da 4x | +24 dB drive üstünde canlıda aliasing duyulabilir |
| 3-Band EQ | SVF shelf, bell, shelf | Gerekmez (doğrusal) | Nyquist yakınında eğri daralır |
| Pro EQ | 12 bant. Vicanek analog eşlemeli biquad; Linear Phase'de bölmeli FFT konvolüsyon | Gerekmez (doğrusal) | 18 kHz'de analog eğriden en çok 0.9 dB sapar. Linear Phase kick'lerde ön çınlama yapabilir, 32 / 53 / 96 ms gecikir |
| Formant Filter | 5 ünlü arasında gezen, değişen işaretlerle toplanan 4 paralel band-pass; her formantın bant genişliği ayrı | Gerekmez | Sabit ünlü tablosu, ses yolu modeli değil |
| Comb Filter | Kübik okuma, sönümlü geri besleme | Tavan olarak 1x tanh | Yalnızca çok yüksek seviyede doyar |
| Resonator | 4 akortlu gecikme hattı (Karplus-Strong türü) | Gerekmez | Çok yüksek notalarda kübik okuma tizi kısar |
| Disperser | 4-32 seri 2. derece all-pass | Gerekmez | |
| Drive | 12 eğri, 1-3 kademe, tilt, DC blocker | Tam antitürevli 1. derece ADAA, üstüne 1x / 2x / 4x / Auto (polyphase IIR) | 7 kHz sinüs, +30 dB, 2x: katlanan bileşenler -42 ile -52 dB arası, Rectify -24 dB, Fold ve Sine -15 dB (4x seç). Crush'ta ADAA yok |
| Bitcrush | Sample-hold ve kuantalama | Yok | Aliasing efektin kendisidir |
| Erosion | 1 ms'den kısa bir gecikmenin sinüs, gürültü ya da stereo gürültüyle ses hızında modülasyonu | Yok | Kübik okuma 6 kHz'in üstünü biraz yumuşatır |
| Compressor | Clean: ileri beslemeli VCA. FET: 1176 tarzı geri beslemeli dedektör, en hızlı attack 20 µs. Opto: LA-2A tarzı RMS dedektör, iki kademeli release. SC HPF 24 dB/oct | Yok (1x) | Devreyi değil davranışı modeller. Look-ahead yok |
| Multiband OTT | 3 bant LR4, yukarı ve aşağı sıkıştırma. Bant kazançları kayarak değişir (0.3 / 0.7 ms), yükseltilen kısmın yumuşak bir tavanı vardır; kazancın kendisi tıkırdamaz | Yok (1x) | Oranlar sabit |
| Limiter | 1 ms look-ahead, monotonik kuyruk, iki kademeli release. True Peak sample'ların arasındaki dalgayı 4x okur | Dedektör 4x (48 katsayılı Kaiser sinc) | True Peak tavanın altında 0.45 dB pay bırakır |
| Gate | Histerezisli ve hold'lu tepe kapısı | Yok | Look-ahead yok |
| Transient Shaper | Attack ve Sustain için ayrı dedektörler | Yok | Look-ahead yok |
| Trance Gate | Tempoya kilitli 16 adım | Gerekmez | |
| Chorus / Flanger / Phaser | Her biri kendi hızında 3 ses / kübik okuma, isteğe bağlı Thru-Zero / 2-12 kademe 1. derece all-pass | Flanger ve Phaser geri beslemesinde 1x tanh | Geri besleme yüksekken biraz doyar. Chorus ıslak sesin en tizini yumuşatır |
| Pitch Shifter, Poly | Faz kilitli STFT (signalsmith-stretch) | Gerekmez | 150 ms gecikir, FL'e bildirilir. Sert vuruşlar biraz yayılır |
| Pitch Shifter, Classic | Üst üste binen iki okuma kafası, gecikmesiz | Yukarı kaydırırken 8. derece low-pass | Akorlar ve kısa grain'ler titrer |
| Frequency Shifter | IIR Hilbert çifti, tek yan bant | Yok | Nyquist'i aşan tizler geri katlanır |
| Ring Mod | Sinüs, üçgen, kare ya da sidechain | Kare: polyBLEP | Nyquist'i aşan yan bantlar geri katlanır |
| Delay | Stereo, ping-pong, tape; ters okuma | 1x tanh | Yüksek seviyede tekrarlar doyar |
| Reverb | 8 hatlı FDN, Hadamard matrisi, her hatta ayrı LFO, erken yansımalar. Hall, Plate, Room, Shimmer | Gerekmez | Size oynarken perde kayar. Shimmer'ın oktavı iki okuma kafasından gelir, hafifçe titrer |
| Granulator | En çok 64 tane, canlı giriş ya da ses dosyası | Yukarı perdede bant sınırlı sinc | Çok yoğun ve tiz bulutta canlıda daha hafif çekirdek kullanılır, render'da asla |
| Spectral FX | 2048 noktalı STFT: freeze, blur, shift, formant, gate; 13 gam ve akora kilit | Gerekmez | 2047 sample gecikme. Vuruşlar yayılır |
| Time Shaper | Bir okuma kafasını ve seviyeyi süren iki çizim, ölçüye kilitli | Bant sınırlı sinc | 40 sample gecikme, en çok 4 bar |
| Time / Tape | Değişken hızlı okuma kafası | Bant sınırlı sinc | 40 sample gecikme |
| Stutter / Reverser / Tape Stop | Tempolu tekrar / ters dilimler / yavaşlayan okuma kafası | Kübik okuma; Stutter yukarı perdede bant sınırlı sinc | Reverser iki sample arasında 12 kHz'de 1 dB kaybeder |
| Gain / Stereo | Kazanç, pan, faz çevirme / genişlik, Mid ve Side seviyesi, Haas, bas mono | Gerekmez | |

2.7'den önce kaydedilen projeler kendi sürümlerinin motorlarıyla açılır ve aynı sesi verir. Bir modülü 2.7 motoruna geçirmek için kartın başlığına sağ tıklayıp **New sound engine**'i seç.

**Yüklenen plugin'ler** yalnızca bilgisayarındaki standart VST3 klasörlerinden açılır: `C:\Program Files\Common Files\VST3` ve `%LOCALAPPDATA%\Programs\Common\VST3`. Başkasından gelen bir patch, başka bir klasörden ya da ağdan plugin başlatamaz. 2.7.0'a kadar başlatabiliyordu; başkalarının patch'lerini açmadan önce güncelle. Ayrıntılar ve sorun bildirme yolu: [SECURITY.md](SECURITY.md) (İngilizce).

Gecikme FL Studio'ya bildirilir ve orada telafi edilir. Host, Raf'ı bypass ettiğinde temiz ses aynı gecikmeyle çıkar ve zamanında kalır. FL mikserindeki slot ışığı farklıdır: FL plugin'i hiç çağırmaz ve gecikmesini de bırakır. Bu yüzden gecikmeli bir rack, çalarken açılıp kapatılınca zamanda sıçrar. Sıçrama olmadan karşılaştırmak için slotu açık bırakıp Raf'ın Dry/Wet'ini 0'a çek. Bildirilen değer bütün lane'lerin toplamıdır; yönlendirmeyi değiştirmek bu yüzden şarkıyı kaydırmaz. Birden çok paralel lane'de gecikme varsa değer gerekenden yüksek olur.

## Kaynaktan derleme

Windows, "Desktop development with C++" bileşeniyle Visual Studio 2022 ya da yenisi ve CMake 3.22 ya da yenisi gerekir. JUCE 9.0.7 ilk yapılandırmada indirilir; elindeki kopyayı kullanmak için `-DJUCE_DIR_PATH=<klasör>` ver.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --target Raf_VST3 RafTests
```

Eklenti `build\Raf_artefacts\Release\VST3\Raf.vst3` içine yazılır.

`build.ps1` aynı işi Visual Studio ile gelen CMake ve Ninja ile yapar. Yayınlanan sürümler `build.ps1 -Toolset 14.44 -Sdk 10.0.22621.0` (Visual Studio 2022) ile derlenir: başka bir derleyici ya da Windows SDK ile eklenti çalışır, ama hesapları farklı yuvarlanır ve bit düzeyindeki bazı testler geçmeyebilir. `package.ps1` zip'i, kurulum programını ([Inno Setup](https://jrsoftware.org/isinfo.php) kuruluysa) ve denetim değerlerini üretir.

### Testler

`RafTests.exe <bölüm>` tek bir bölümü, `test.ps1` hepsini, `test.ps1 -Ci` masaüstü ve başka plugin istemeyenleri çalıştırır. CI sonuncusunu kullanır.

- `compat <eski Raf.vst3>` eski bir sürümün kaydettiği projeleri açar ve sesi örnek örnek karşılaştırır. 1.0.0'dan beri her sürümde fark 0.000000 olmalıdır.
- `blowup` bütün modülleri aşırı kazançta NaN, Inf ve +100 dB girişle çalıştırır, ses iş parçacığındaki bellek ayırmalarını sayar.

Kodu değiştirecekler için kurallar [CONTRIBUTING.md](CONTRIBUTING.md) dosyasında (İngilizce).

## Sonsuza kadar ücretsiz, destek olmak istersen

Raf ücretsizdir ve öyle kalacak: ücretli sürüm, deneme süresi ya da kilitli modül yok. Bağış yapanlara teşekkür olarak ayrı bir bonus paket verilir: Raf için ek presetler ve Sound Design adlı FL Studio template'i. Paket henüz çıkmadı; bağlantısı [web sitesinde](https://pegahertz.github.io/raf/#support) olacak. Paket bu deponun parçası değildir ve deponun lisansına girmez.

## Lisans

Raf, [GNU Affero General Public License v3.0](LICENSE) ile lisanslıdır. JUCE'yi de AGPLv3 ile kullanır. Diğer bileşenler [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) dosyasındadır.


VST, Steinberg Media Technologies GmbH'nin tescilli markasıdır. FL Studio, Image-Line'ın markasıdır. Raf'ın ikisiyle de bağı yoktur, onaylarını taşımaz. "1176" ve "LA-2A" adları yalnızca bir modun hangi tür kompresörü örnek aldığını anlatmak için geçer.
