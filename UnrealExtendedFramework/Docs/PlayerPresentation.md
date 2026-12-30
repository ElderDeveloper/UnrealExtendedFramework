# Oyuncu pencereleri, bildirimler ve geçiş sesleri

[UEFPlayerPresentationSubsystem](../Source/UnrealExtendedFramework/Systems/UI/EFPlayerPresentationSubsystem.h) her yerel oyuncunun pencerelerini ayrı tutar. [Yükleme geçişleri](LoadingTransitions.md) aynı oyun örneği içinde paylaşılır. Yükleme sistemi tek başına da çalışır.

## İlk kurulum

1. Blueprint’te ilgili **Local Player** üzerinden **Player Presentation Subsystem** al. Her oyuncuda yalnızca kendi alt sisteminin olaylarına bağlan.
2. **On Retry Requested** olayında verilen eski kimliği **Find Loading Transition** ile sorgula. Yalnızca hâlâ geçerli olan başarısız işlemi yeniden başlat. Yeni çağrının döndürdüğü kimliği sakla. Otomatik harita açma kullanıyorsan aynı geçiş için ikinci bir `OpenLevel` çağırma.
3. **Configure Transition UI** ile yeniden denemeyi etkinleştir. İsteğe bağlı olarak yalnızca menü komutlarını taşıyan bir `FEFInputMappingSpec` ve müzik sınıfını kısan bir `USoundMix` ver. Girdi önceliği oynanış eşlemesinden yüksek olmalı. Kayıtlı bir eşlemenin gerçekten uygulandığını `IsInputMappingOverrideApplied` ile sorgulayabilirsin. Daha yüksek öncelikli bir bağlam kazanırsa pencere açılmaz ve bu denemedeki tanıtıcı bırakılır. Piyon başka bir yerel oyuncuya geçtiğinde eski oyuncunun penceresi yeni oyuncunun eşlemesini değiştiremez. Eşleme verdiğinde oyuncu denetleyicisinde veya o oyuncunun piyonunda [UEFInputMappingComponent](../Source/UnrealExtendedFramework/Systems/Input/EFInputMappingComponent.h) gerekir.
4. **On Player Notice** olayında projenin bildirim widget'ını göster. **Queue Player Notice** çağrısı bu dinleyici bağlı değilse veya sıra doluysa `false` döner. Anahtar olarak örneğin `Inventory`, metin olarak çevrilebilir bir `FText` ve kimlik olarak başarısız geçişi ver.

## Pencere ve odak

**Push Player Modal** aynı oyuncuya ait, henüz bir yere eklenmemiş bir `UserWidget` bekler. Başarılı çağrı pozitif bir pencere kimliği verir. Görüntü alanı, odak veya belirtilen girdi eşlemesi alınamazsa geri dönüş sıfırdır. Açık pencerelerden yalnızca en üstteki etkin kalır. **Pop Player Modal** yalnızca bu pencerenin kimliğini kabul eder. Kapanırken kendisinin aldığı geçici eşlemeyi bırakır ve önceki odağa dönmeyi dener. Önceki bileşen kaybolduysa alttaki pencereye veya oyuncunun görüntü alanına döner.

**Handle Presentation Command** için `UI.Command.Back` ve `UI.Command.Accept` kullanılabilir. Varsayılan yeniden deneme düğmesi Enter ve kumandanın alt yüz düğmesiyle çalışır. Escape ve sağ yüz düğmesi kapatır. Özel widget kendi ilk odağını ve iç gezinmesini belirleyebilir. Yükleme başlarken eski pencereler kapanır. Başarısızlıkta yükleme katmanı kalkana kadar yeniden deneme bekler. İptal yeni hata penceresi açmaz. Yeniden deneme kapatıldığında bekleyen istek temizlenir ve açık yeniden deneme penceresi en üste geldiğinde kapanır. Hazırlık aşamasına girmeden sonlanan bir geçiş de önceki yeniden denemeyi geçersiz kılar. Yerel pencere on saniye içinde kurulamazsa **On Retry Unavailable** üzerinden aynı kimlikle alternatif sunum isteği gelir.

Bildirimler yükleme sırasında ve açık bir pencere varken bekler. En fazla 64 bekleyen kayıt tutulur. Büyük öncelik önce gelir, eşitlikte giriş sırası korunur. Aynı anahtar ve pozitif geçiş kimliği bekleyen listede veya son 64 teslimatta yinelenemez. Kimlik sıfırsa bağımsız bildirim sayılır.

## Ses ve erişilebilirlik

İlk yerel oyuncunun `Music Duck Mix` ayarı paylaşılan ses cihazını yönetir. Örneğin `Music` sınıfı için 0,3 çarpanı ve kısa bir geçiş süresi tanımla. Ses karışımı yükleme veya sinematik sürdükçe bir kez etkin kalır. Sinematik başında **Begin Cinematic Audio**, bitiş ve atlama olaylarının ikisinde de **End Cinematic Audio** çağır. Son neden ortadan kalkınca karışım kaldırılır. Kayıtlı kullanıcı ses düzeyi değiştirilmez.

Geçiş profilinde **Reduce Motion**, **High Contrast** ve **Fast Presentation** ayrı seçilebilir. Proje özel widget fabrikası kullanıyorsa aynı erişilebilirlik koşullarını kendi görünümüne uygular. Yeniden deneme metinleri `ExtendedFramework` tablosundaki `Loading.Failure` ve `Loading.Retry` satırlarıdır.

## Paketleme öncesi kontrol

İçerik Tarayıcısı'ndaki veri doğrulaması ile [editör komutu](../Source/UnrealExtendedFrameworkEditor/Loading/EFValidateTransitionsCommandlet.cpp) aynı [profil denetimini](../Source/UnrealExtendedFramework/Systems/Loading/Data/EFTransitionValidation.cpp) kullanır.

```text
UnrealEditor-Cmd.exe Game.uproject -run=EFValidateTransitions -RequireProfiles -unattended -nop4 -NullRHI
```

Eksik zorunlu varlık, çözülemeyen görsel, geçersiz katman ölçüsü veya User Interface alanı dışındaki materyal hata üretir. Profilin proje ayarlarından devraldığı arka planlar, yazı tipi ve kullanılan materyal katmanları da denetlenir. Bilerek boş bırakılan materyal satırı dizini korur. Başarılı doğrulama 0, geçersiz profil 1, `-RequireProfiles` verildiğinde profil bulunmaması 2 döndürür. Bu adımı cook öncesi çalıştır. Editördeki denetim varlıkları eşzamanlı çözebilir.

Gerçek görüntü alanında iki oyuncuyla ayrı ayrı pencere aç. İkinci oyuncunun penceresini kapatırken ilk oyuncunun odağını ve giriş bağlamını kontrol et. Aynı hatayı iki kez gönder. Yeniden denemeyi klavyeyle çalıştır ve geç gelen ilk kimliğin yeni bekleyişi kapatamadığını doğrula. Bu adımlar NullRHI ile ölçülemez.
