# Modular Settings ile girdi ve ses

Framework bu özellikler için Foundation **1.10.0** veya uyumlu daha yeni bir 1.x sürümü kullanır. [Extended Settings](../Source/UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h) içindeki yerel ayar kapsayıcıları, cihaz kuralları, kayıt ve geri alma akışı korunur. Kontroller yerel oyuncuda, ses cihazları oyun örneğinde, etkin miksler dünyada yönetilir. EOS isteğe bağlıdır.

Ayar sisteminin kendisi (kapsamlar, onay akışı, kayıt, cihaz kuralları, menü satırları) için [Modular settings](ModularSettings.md) rehberine bak. O rehber İngilizcedir.

## İlk kurulum

1. **Project Settings → Extended Framework → Extended Settings** altında **Local Settings Containers** listesine projenin ayar kapsayıcısını ekle. **Controls** satırlarını [EFInputSettings.h](../Source/UnrealExtendedFramework/ModularSettings/Settings/Examples/EFInputSettings.h) içindeki sınıflardan seç. Aynı kapsamda her etiketi bir defa kullan.
2. Enhanced Input içinde kullanıcı ayarlarını etkinleştir. Yeniden atanabilir her eşlemeye benzersiz bir **Player Mappable Key Settings** adı ver. Bir eylemi birden çok tuşla kullanıyorsan ad, slot ve gerektiğinde donanım kimliğini açıkça belirt. Her oyuncunun kullandığı IMC'yi kendi Enhanced Input User Settings nesnesine kaydet.
3. IMC içindeki eşlemelere aşağıdaki modifier'ları ekle. Framework ortak Input Action ve IMC varlıklarını çalışırken değiştirmez. Bu adım, aynı eyleme bağlı fare ve gamepad'in farklı işlenmesini sağlar.
4. **Data Asset → EF Audio Mix Profile** oluştur. **Audio Mix Profile** alanına ata. Aşağıdaki ses bölümünde anlatılan kullanılmayan kanalları kaldır. Profil atamayan projeler mevcut ses satırlarıyla devam edebilir.
5. **Extended Framework → Framework** altından **Input Inspector** ve **Audio Inspector** sekmelerini aç. PIE başlat, istemciyi ve ilgili yerel oyuncuyu seç.

## P0 ve P1 · Ayarların uygulanması

[UEFInputPreferencesSubsystem](../Source/UnrealExtendedFramework/Systems/Input/EFInputPreferencesSubsystem.h) oyuncuya uygulanmış değerleri tutar. Yerel ortak ayar satırları yerel oyunculara dağıtılır. Oyuncuya ait ayarlar yalnızca sahibine gider. Bölünmüş ekranda her widget için doğru **Owning Player** değerini ver. Ayar ve tuş yakalama işlemleri bu oyuncuyu kullanır. Yeni katılan oyuncu, açık ayar ekranında bekleyen değişikliği devralmaz. `SetInputPreferences` geçersiz bir tercih kümesini uygulamadan reddeder. Ortak bir satır daha sonra uygulanırsa ilgili alan güncellenir.

| Eşleme | Önerilen işlem sırası | Dikkat |
| --- | --- | --- |
| Fare X/Y | Smoothing → Acceleration → Invert Axis → Sensitivity | Kaynak Mouse. Tek boyutlu Y değerini swizzle öncesinde işliyorsan Vertical Axis 1D seç. |
| Tekerlek | Sensitivity | Kaynak Wheel. Fare hassasiyetinden bağımsızdır. |
| Sağ veya sol çubuk | Calibration → Dead Zone → Response Curve → Invert Axis → Sensitivity | Kaynak Controller. Radyal işlem için iki ekseni aynı Axis2D eşlemesinde tut. |
| Basılı tutma veya aç/kapat | Extended Hold Or Toggle trigger | Tercihi Toggle Instead Of Hold belirler. Tuş bırakıldığında da eylem durumu değerlendirilir. |

[Modifier sınıfları](../Source/UnrealExtendedFramework/Systems/Input/Modifiers/EFInputModifiers.h) açıkça eklendikleri aşamada çalışır. Aynı hassasiyet ya da ölü bölgeyi hem eylemde hem eşlemede uygulamak sonucu iki kez değiştirir. Hassasiyet çarpanı ortak değer ile X veya Y değerinin çarpımıdır. Titreşim açık/kapalı durumu ve kuvveti oyuncunun denetleyicisine uygulanır.

- İç eşik 0–0,5 aralığındadır. Dış eşik 0,51–1 aralığında tam değere ulaşılacak noktadır. Eksen başına veya radyal işleme seçilebilir. Linear, Exponential ve bir `UCurveFloat` atanmışsa Custom seçenekleri vardır. Eğrinin girişi ve çıkışı 0–1 aralığındadır.
- Kalibrasyonda çubuğu bırakıp `BeginStickCalibration` çağır. Ham örnekleri tüm yönlerde `AddStickSample` ile topla. Her yönde en az 0,25 hareketten sonra `EndStickCalibration(true)` çağır. Eksik örnek veya iptal önceki kalibrasyonu korur. İşlemciye kalibre edilmiş değeri örnek olarak geri verme.
- Eski tek tuş satırlarında geçerli bir varsayılan tuş tanımla. Varsayılanı olmayan satır sıfırlamada tekrar kendini çağırmaz. Tek satırın kayıt sahibi Modular Settings'tir. Aynı eşlemeyi aşağıdaki profil düzenleyicisiyle de kalıcı yazmaktan kaçın.
- **Local** kapsamındaki bir satırda onay beklenirken başka bir satırın otomatik kaydı yalnızca onaylanmış değerleri yazar. Örneğin ses düzeyini düzenlerken çıkış cihazını değiştir, ardından ses düzeyi değişikliğini iptal et. Oyun yeniden açıldığında son onaylanan düzey korunmalı.
- **Player** kapsamındaki ayarları her yerel oyuncunun kendi bileşenine bağla. Platform kullanıcısı 0, `EFPlayerSettings` dosyasını ve eski kaydı taşıma yolunu korur. Diğer kullanıcılar `EFPlayerSettings_User_<id>` dosyasını kullanır. Sıraya dayalı eski `EFPlayerSettings_2` gibi dosyaların sahibi doğrulanamadığı için dosyalar korunur ve otomatik aktarılmaz. Aynı platform hesabını paylaşan ikinci bir misafir birinci oyuncunun dosyasına yazamaz. Hesap değişiminde yeni oyuncu bileşeni kullan.

## P2 · Tuşlar ve cihaz profilleri

Her widget kendi **Owning Local Player** değerini kullanmalı. Eski oyun örneği API'si birinci oyuncuya hizmet eder. Yeni ekranlarda [UEFLocalInputBindings](../Source/UnrealExtendedFramework/ModularSettings/Settings/InputBinding/EFLocalInputBindings.h) kullan.

1. `GetAvailableKeyProfiles`, `CreateKeyProfile` ve `SetActiveKeyProfile` ile profili seç. `SetReservedKeys` ile oyunun düzenlemeye kapattığı tuşları bildir.
2. Kısayol desteği için eşlemeye **Extended Binding Chord** implicit trigger'ı koy. `Target` içindeki ad, slot ve donanım eşlemeyle aynı olmalı. `ProfileId` boş kalmalı. Her yerel oyuncuda `RegisterChordContext(IMC)` çağır. Aynı ana tuşu kullanan düz eşlemeye de bu tetikleyiciyi ekle. Widget'ta `bCaptureChords` ile Ctrl, Shift, Alt ve Cmd yakalamayı aç. Varsayılan iptal tuşu Escape'tir.
3. `BeginBindingEdit` ile taslağı aç. `ResolveTarget` belirsiz bir eşlemeyi reddeder. `SetBinding` veya `SetBindingChord` kullan. Çakışma için `PrepareConflict` veya `PrepareChordConflict` sonucunu sakla. Onayda `ResolveConflict` ile takas veya değiştirme seç. Takasın iki yönü de denetlenir. Üçüncü bir eşlemeyle çakışan takas reddedilir. Vazgeçildiğinde `CancelConflict` çağır.
4. `ApplyBindingEdit` veya `DiscardBindingEdit` ile bitir. Arada değişmiş bir profil ya da eşleme için eski onayı kullanma. Tuş profili sıfırlandığında o profile ait ek kısayol bitleri de temizlenir. Tuşları Enhanced Input saklar. Ek kısayol bitleri kullanıcı başına `EFInputChords_<id>` yuvasına gider. Yazma başarısızlığını kontrol et. Ayrı kayıtlar arasında dosya sistemi düzeyinde atomiklik yoktur.

Doğrudan tuş atama ve sıfırlama çağrılarında dönüş değerini kontrol et. Varsayılan tuş artık başka bir eyleme atanmışsa önce çakışmayı çöz. Bir satırı veya profili sıfırlamak kilitli bir tuşu değiştirecek ya da yeniden atayacaksa tüm işlem iptal edilir.

İlk kullanımda kısayol dosyası yoksa normal tuşlar çalışır. Mevcut dosya okunamıyorsa, bozuk kayıt içeriyorsa veya yüklü profil başka bir kullanıcıya aitse **Extended Binding Chord** tetikleyicisi girdiyi reddeder. Böylece yalnızca K tuşuna basmak Ctrl+K eylemini tetiklemez. Okuma hatasında düzenleme de engellenir ve denetleyici değiştiğinde okuma yeniden denenir. Değişen kısayol bilgisi kaydedilemezse yeni temel tuşlar diske yazılmaz.

[UEFInputDeviceSubsystem](../Source/UnrealExtendedFramework/Systems/Input/EFInputDeviceSubsystem.h) yerel oyuncunun etkin cihazını ve ikonlarını paylaşır. Küçük analog hareketleri ayıklar. Üretici bilgisi olmayan gamepad için GenericGamepad kullanır. Platformun sağladığı bilgiyi `SetGamepadTypeOverride` ve `SetDeviceProfileKey` ile eşleyebilirsin.

[UEFInputDeviceProfiles](../Source/UnrealExtendedFramework/Systems/Input/EFInputDeviceProfiles.h) için `SaveDeviceProfile(GetDeviceProfileKey(), true)` çağrısı tercihleri, kalibrasyonu ve etkin tuş profilinin adını kaydeder. Yalnızca tercihleri saklamak için ikinci parametreyi false ver. `LoadDeviceProfile` elle geçiş yapar. `SetAutomaticDeviceProfiles(true)` kayıtları belleğe alır ve etkin cihazı izler. Cihaz değişirken dosya yazılmaz. Kayıt yoksa, profil geçersizse veya tuşlar düzenleniyorsa mevcut ayarlar korunur. Çubuk kalibrasyonu sürerken kaydetme ve yükleme engellenir. Kalibrasyonu bitirdikten sonra gerekirse profili elle yükle. Aynı profil anahtarında yalnızca ikonlar değişirse profil tekrar yüklenmez. Otomatik geçişin sonucunu `OnDeviceProfileResult` bildirir. Bu olay içinde etkin cihaza yedek bir profil anahtarı verirsen bildirim bitince yeni anahtar denenir. Aynı geçişte her anahtar bir kez denenir ve en fazla sekiz anahtar değerlendirilir. Kullanıcı değişince hizmeti yeni hesap için yeniden etkinleştir. Yuva adı `EFDeviceControls_<id>`, kimlik platform kullanıcı indeksidir.

### Ayarlar menüsünden onaylama

Ortak bir Uygula düğmesi kullanıyorsan [Settings Session](ModularSettings.md#one-apply-button-for-a-menu) açarken Bindings seçeneğini etkinleştir. Bu durumda ayrı bir `BeginBindingEdit` çağırma. Sadece tuşları düzenlemek için Local seçimini kaldırabilirsin. `GetPendingChanges` önceki ve yeni tuşları, bekleyen çakışmayı ve ekran önizlemesini ayrı gösterir.

Bağımsız tuş menüsünde `ValidateBindingEdit` ile taslağı denetle. `ApplyBindingEditDetailed` profil değişimini, çakışmayı ve geçersiz atamayı ayırt eder. `AppliedSaveFailed` tuşların oyunda değiştiğini fakat kaydın başarısız olduğunu bildirir. `SaveBindings` ile yalnızca kaydı yinele. `SaveRequested` Enhanced Input'a kayıt isteği gönderildiğini belirtir. Motor bu çağrıda dosya yazımının sonucunu bildirmez.

### Oyun ekranında etkin tuşu gösterme

`GetActiveInputPrompts` etkin bağlamda gösterime açılan eşlemeleri döndürür. Eski arayüzler `Keys` alanını kullanabilir. Kısayol gösterirken `Bindings` içindeki her kaydın `Chord` ve `Target` alanlarını birlikte oku. `Keys` ana tuşları tekilleştirdiği için bu iki diziyi aynı indeksle birleştirme.

Tek eylem için [GetActionInputPrompt](../Source/UnrealExtendedFramework/Systems/Input/EFPlayerMappableKeySettings.h) çağrısına ilgili yerel oyuncuyu, etkin IMC’yi ve eylemi ver. Sorgu oyuncunun kullandığı cihazı, uygulanmış profili ve canlı Enhanced Input tuşlarını dikkate alır. Bir eşlemenin adı ve varsayılan tuşu birden fazla satıra uyuyorsa **Extended Binding Chord** üzerindeki slot ve donanım kimliğini belirt. Belirsiz, silinmiş veya gizlenmiş tuşlar gösterilmez.

Gameplay kullanan projelerde [GetSlotInputPrompt](../../UnrealExtendedGameplay/Source/UnrealExtendedGameplay/InteractionSystem/EGInteractionSystemComponent.h) ile etkileşimin `InputTag` değerini ve IMC’yi ver. Sonuç boşsa önceki tuşu temizle. İpucunu `OnPromptsChanged`, `OnBindingsChanged`, `OnInputDeviceChanged` ve eşlemeler yeniden kurulduğunda güncelle. Yalnız simgeyi yenilemek için etkileşimi yeniden başlatma.

### Oyuncuya özel altyazılar

Tek satır için `ExecuteSubtitleForPlayer` kullanılabilir. Genel istek ve sıralı altyazılarda `PlayerOnly` seçildiğinde `TargetPlayer` alanına aynı dünyadaki oyuncu denetleyicisini ver. Alıcı eksikse işlem sıfır döner. Sıra sırasında alıcı kaybolursa sonraki satır dağıtılmaz. Otomatik widget her oyuncunun kendi ekranına eklenir. Özel widget kullanan projeler ekran yerleşimini kendileri yönetir.

`bWaitForAudio` açıkken sıra, seçilen ses varlığının sonlu süresini kullanır. Projede `bForceSubtitleDuration` etkinse pozitif olarak tanımlanan satır süresi önceliklidir. Kullanılabilir ses süresi yoksa yazının süresi veya metin uzunluğu kullanılır. Başlangıç gecikmesi bir kez eklenir. Ağ oyununda süreyi sunucunun dili belirler. Farklı dillerdeki kayıtların uzunluğu değişiyorsa eşzamanlı gösterim için ortak bir satır süresi tanımla.

## P3 · Ses miksini kurma

[UEFAudioMixProfile](../Source/UnrealExtendedFramework/Systems/Audio/EFAudioMixProfile.h) için süresiz bir Sound Mix seç. Her kanal için ayrı bir Sound Class bağla. Başlangıç listesi Master, Music, SFX, Voice, Ambient, UI, Dialogue, Cinematic ve VoiceChat içerir. Projenin kullanmadığı kanalları sil. Yeni bir kanal için benzersiz bir `Settings.Audio` alt etiketi, sınıf, ad ve 0–1 varsayılan ses düzeyi tanımla.

- Standart ses etiketiyle daha önce tanımlanmış bir ses satırı varsa değeri ve varsayılanı korunur. Profil hedef sınıfı belirler. Eksik satırlar cihaz kuralları ve kayıt yüklemesinden önce üretilir. Geçersiz profil kısmen kurulmaz.
- Master sınıfının çocuklarını ve `bApplyToChildren` seçimini ses ağacına göre ayarla. Arka planda sessize alma yalnızca profilin yönettiği sınıfları etkiler. İşletim sistemi ses düzeyi değişmez.
- Oyun sesi ile ara sahne müziğini geçici olarak dengelemek için `AcquireDuck(Source, DuckMix)` ile bir tanıtıcı al. Süresiz, ayrı bir mix kullan. Her isteğin tanıtıcısını `ReleaseDuck` ile bırak. Son istek bitince miks kaldırılır. Oyuncu sunum sisteminin yükleme ve sinematik istekleri ayrıca izlenir.
- **EF Accessibility Submix Preset** oluştur. Aynı preset'i hem stereo Sound Submix'in efekt zincirine hem profilin **Accessibility** alanına ekle. İlgili sesleri bu submix'e yönlendir. Normal düz geçiş yapar, Night yüksek tepeleri bastırır, Wide sessiz kısımları en fazla 6 dB azaltır. Mono sol ve sağı ortalar. Denge karşı tarafı azaltır. Geçiş süresi 10 ms'dir. Çok kanallı aynı giriş/çıkış düzeni olduğu gibi geçer.
- Aynı preset'i kullanan akışlar kontrol değerlerini paylaşır. `SetControls` oynatma kopyasını günceller. Varlıkta tanımladığın varsayılan değerleri korur. PIE'de bağımsız miks deneyleri için ayrı süreç kullan. VoiceChat sınıfının düzeyi yalnızca bu sınıfa yönlendirilmiş sesi etkiler. Harici sağlayıcının kendi çıkışı ayrı yönetilir.

## P4 · Cihazlar ve izin

[Ses cihazı hizmeti](../Source/UnrealExtendedFramework/ModularSettings/Settings/AudioDevice/EFAudioDeviceSubsystem.h) seçilen cihazı ve gerçekten kullanılan rotayı ayrı tutar. Default, sistem varsayılanını izler. Eşit isimli cihazlar kimlikleriyle ayrılır. Liste yenilenirken seçim cihaz kimliğine göre korunur. Mikrofon listesi değiştiğinde eski ölçüm durur. Ölçüm talebi sürüyorsa etkin giriş yeniden açılır. Windows'ta `GetOutputCapabilities` kanal sayısı, örnekleme hızı ve destekleniyorsa uzamsal nesne kapasitesini sorgular. Bu bilgi uzamsal sesin etkin olduğu anlamına gelmez. Diğer platformlar `OutputHardwareProbe` ile bilgi verebilir.

Çıkış göstergesi Windows'ta önce cihazın kendi ölçümünü kullanır. Bu ölçüm yoksa yalnızca etkin çıkış için mikserin frekans analizini (FFT) başlatır. Aynı mikseri izleyen göstergeler analizi paylaşır. Başka bir okuma yoksa son gösterge kapandığında veya paneli gizlendiğinde analiz durur. Blueprint üzerinden doğrudan seviye okumayı bıraktığında analiz normal koşullarda en geç yaklaşık üç saniye içinde kapanır.

1. **Output Test Clip** için projeye ait kısa, düşük seviyeli bir ses ata. `TestOutput` yerel klibi en fazla üç saniye oynatır. `StopOutputTest` hemen durdurur.
2. Yerel mikrofon ölçümü için platform izinlerini al ve gerektiğinde UE Voice modülünü etkinleştir. İzin sonrasında `BeginInputMeter(Consumer, true)`, ekran kapanırken `EndInputMeter(Consumer)` çağır. Widget karşılığı `SetInputMeterEnabled` metodudur. İzin kaybında `RevokeMicrophonePermission` çağır. İzin parametresi işletim sistemi izin penceresini açmaz.
3. Kullanıcı kulaklık taktığını doğruladıktan sonra `StartMicrophoneMonitor(Consumer, true, true)` ile yerel dinlemeyi başlat. Sekiz saniyelik test mono, 16 kHz ve 0,15 ses çarpanı kullanır. `StopMicrophoneMonitor`, rota değişimi ve izin iptali testi sonlandırır. Ölçüm ve yerel dinleme için mikrofon verisi diske yazılmaz veya ağa gönderilmez.
4. [Voice Input Device, Voice Output Device ve Microphone Gain](../Source/UnrealExtendedFramework/ModularSettings/Settings/AudioDevice/EFVoiceSettings.h) isteğe bağlı cihaz kapsamlı satırlardır. Varsayılan sağlayıcı EOS'tur. EOS adaptörü mevcut oturumu kullanır. Mikrofon kazancı sağlayıcının desteklediği aralıkta 0–2 ile sınırlıdır. Bağımsız çıkış desteklenmiyorsa durum Unsupported olur.
5. `GetVoiceRouteStatus` ile durumları izle. Submitted çağrının kabul edildiğini, Confirmed sağlayıcının aynı etkin rotayı bildirdiğini gösterir. Sağlayıcı etkin cihazı doğrulayamıyorsa Submitted kalır. Yeni sağlayıcılar [IEFVoiceRouteProvider](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Audio/EFVoiceRouteProvider.h) üzerinden kaydolur.

## P5 · PIE incelemesi

**Input Inspector** oyuncu, cihaz, tuş profili, etkin bağlamlar, öncelikler, eşlemeler ve eylem durumlarını gösterir. Modifier üzerindeki `TraceLabel` ile giriş ve çıkış değerlerini adlandır. Ham sütun her aşamaya gelen değeri gösterir. Motorun yansıttığı eşleme verisi bulunmadığında ilgili bölüm bunu bildirir. Akışı durdurup filtreleyebilirsin.

**Audio Inspector** tercih edilen ve etkin çıkışı, sesli sohbet taleplerini, profilin sınıf çarpanlarını, miks sahiplerini ve son 64 olayı gösterir. Stereo peak ve RMS değerleri preset'in son işlediği bloktan alınır. Çıkış denemesi ve donanım sorgusu kullanıcı eylemiyle başlar. Pencereyi açmak mikrofon izni vermez. Shipping derlemelerinde Slate denetçileri, modifier gözlemleri ve stereo ölçüm yayını yer almaz.

## P6 · Doğrulama ve paketleme

[UE 5.6.1 ve 5.8.4 denemelerinde](../../Tests/PluginPlans/Verification.md) `EFValidateControls -RequireInput -RequireAudio` bir ayar satırı, bir IMC, iki değiştirici kullanımı ve bir ses profili buldu. Altı örnek varlık her iki Development paketinde ve UE 5.8.4 Shipping paketinde `UnrealPak` ile doğrulandı.

Son editör çalıştırmalarında toplu ortalamaların p50 ve p95 değerleri aşağıdaki gibiydi. Bu tek makine ölçümüne kabul eşiği uygulanmadı. Fiziksel çıkış, mikrofon ve cihaz geçişleri ayrıca sınanmalı.

| Motor | Üç değiştirici p50 / p95 (µs) | 256 kare stereo p50 / p95 (µs) |
|---|---:|---:|
| UE 5.6.1 | 0,103 / 0,112 | 3,206 / 3,572 |
| UE 5.8.4 | 0,102 / 0,132 | 3,169 / 3,841 |

```sh
UnrealEditor-Cmd Demo.uproject -run=EFValidateControls -RequireInput -RequireAudio -unattended -NullRHI
python Tests/PluginPlans/validate.py --engine-root D:/UE_5.6 --project D:/Demo/Demo.uproject --editor-target DemoEditor --game-target Demo --require-controls
python Tests/PluginPlans/validate.py --engine-root D:/UE_5.8 --trial-dir D:/Trials/Controls58 --package-controls
```

- [EFValidateControls](../Source/UnrealExtendedFrameworkEditor/Settings/EFValidateControlsCommandlet.cpp) kapsayıcıları ve varsayılan olarak `/Game` içindeki IMC, profil ve ilgili submix varlıklarını okur. Eklenti içeriğini taramak için `-Root=/MyPlugin` ver. Sıkı seçenekler en az bir Extended modifier ve kurulu bir ses profili gerektirir. Yalnızca isteğe bağlı yapılandırmayı kontrol etmek için `--controls` yeterlidir.
- [Test sürücüsü](../../Tests/PluginPlans/README.md) gerçek otomasyon raporunu arar. `--package-controls` yeni ve izole bir PlanTrial projesinde Development ve Shipping paketleri üretir. Deneme projesinde `/Game/Controls` altına bir eylem, bir eşleme bağlamı, bir ayar kapsayıcısı, bir ses profili, bir SoundClass ve bir SoundMix üretilir. Sürücü her arşivde oyun dosyasını arar ve altı varlığın da paketlendiğini `UnrealPak -List` ile doğrular. Bu kontrol için deneme projesinde IoStore kapalıdır. IoStore kullanan projelerde kendi paketleme ayarlarınla da test et. Projene özgü varlıklar için ayrıca proje paketini çalıştır. Yapılandırmadan yüklenen profil, kapsayıcılar, eğriler ve IMC'lerin cook kapsamına Asset Manager veya Packaging ayarlarıyla girdiğini doğrula.
- `UnrealExtendedFramework.Input.ControlsPerformance` üç ısınma turundan sonra 31 toplu ölçüm alır. Her turda 1024 üç aşamalı girdi ve 32 adet 256 karelik stereo blok işler. Grupların işlem başına ortalamaları için p50 ve p95 mikrosaniye değerlerini raporlar. Donanıma göre belirlediğin tam sayı sınırları `--input-budget-us` ve `--audio-budget-us` ile uygula.
- Fiziksel kabul turunda iki yerel oyuncu ile aynı tuşa farklı eylem ata, profil değiştir, düzenlemeyi iptal et ve yeniden başlat. İki aynı isimli kulaklıkta takıp çıkarma, varsayılan cihaza dönüş, odak kaybı, izin iptali ve EOS oturum değişimini doğrula. Paketlerde denetçilerin yokluğunu, kayıtların geri gelmesini ve stereo dışı çıkışları ayrıca kontrol et.
