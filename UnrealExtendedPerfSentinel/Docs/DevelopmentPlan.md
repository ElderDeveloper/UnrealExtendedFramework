# Unreal Extended PerfSentinel geliştirme planı

Bir oyuncu ana menüden limana geçerken oyun kısa süreliğine takılıyor. Ekip önce son sürümde performansın gerileyip gerilemediğini, sonra hangi karelerin yavaşladığını ve o karelerde neyin çalıştığını bilmek istiyor. **İlk teslim, mevcut rapor sekmesinde bu üç soruyu yanıtlayan bir performans panosu olacak.** Böylece ekip yeni ölçüm eklemeden önce elindeki verinin hangi kararlar için yeterli olduğunu görebilecek.

## Bugün elimizde ne var?

| Alan | Mevcut yetenek | Açık kalan soru |
| --- | --- | --- |
| Çalışma zamanı | [Runtime Monitor](../Source/UnrealExtendedPerfSentinel/PerfSentinelRuntimeMonitor.cpp) kare ve sayaç örnekleri alıyor. [Olay kaydedici](../Source/UnrealExtendedPerfSentinel/PerfSentinelEventRecorder.cpp) harita geçişlerini, seviye değişimlerini ve çöp toplama (GC) olaylarını kaydediyor. | Aynı rotanın hangi bölümünde performans geriledi? |
| Varlıklar ve bellek | [TraceServices çözümleyicisi](../Source/UnrealExtendedPerfSentinelEditor/PerfSentinelAnalyzeCommandlet.cpp) sağlayıcıların sunduğu paket yüklerini, dosya işlemlerini ve bellek tahsislerini çıkarıyor. Çalışma zamanı sayaçları sınıf sayılarını izliyor. | Bölgeden çıkıp geri döndükten sonra hangi sınıflar büyümeye devam ediyor? |
| Ağ | [Bağlantı örnekleyicisi](../Source/UnrealExtendedPerfSentinel/PerfSentinelNetworkSampler.cpp) gecikme, trafik, kayıp ve güvenilir iletilerde birikmeyi ölçüyor. Ağ izi, içeriğin bit maliyetini gösteriyor. | Bir etkileşimin hangi aşamasında gecikme oluştu? |
| Blueprint, shader ve materyal | [Rapor özeti](../Scripts/perf_sentinel_brief.py) zamanlayıcı adlarından olası takılma nedenlerini sınıflandırıyor. [Runtime Monitor](../Source/UnrealExtendedPerfSentinel/PerfSentinelRuntimeMonitor.cpp) derleme kuyruğunu ve PSO önbelleğine ilişkin verileri topluyor. | Maliyet hangi Blueprint işlevine veya materyale güvenle bağlanabilir? |
| Cook boyutu ve World Partition | Yükleme sırasındaki bayt sayıları ve seviye olayları var. Paketlenmiş içeriğin disk maliyeti ve tek tek hücrelerin yaşam döngüsü için ek veri gerekiyor. | Yeni sürümde hangi içerik büyüdü ve hangi hücre geç hazırlandı? |
| Raporlama | [Slate rapor sekmesi](../Source/UnrealExtendedPerfSentinelEditor/PerfSentinelReportView.cpp) en yeni raporu açıyor. P99, takılmalar, kapsam uyarıları, ağ özeti, bulgular ve CI sonucu görülebiliyor. | Hangi referans kullanıldı, hangi sınır aşıldı ve bunu hangi kayıt destekliyor? |

## 1. aşama · Performans panosu

İlk pano **P99 kare süresini, dakika başına takılma sayısını, bellek değişimini ve ağ bütçesini** gösterecek. P99, karelerin yaklaşık yüzde 99'unun altında kaldığı süreyi ifade eder. Her gösterge birimi, kaynağı, ölçüm aralığını ve varsa proje sınırını taşıyacak. Üst satırda senaryo, harita, rol, derleme, kayıt profili ve karşılaştırma durumu görünecek.

### Kullanıcı akışı

1. **Extended Framework → PerfSentinel → Capture Profile** altında `Standard` seçilir. Karşılaştırmada kullanılacak donanım ve ayarlarla referans sürümde ısınma tamamlanır. Örnek projede kayıt `L_Menu` haritasında başlatılır. [Konsol komutları](../Source/UnrealExtendedPerfSentinel/PerfSentinelConsoleCommands.cpp) akışın ilgili anlarında çalıştırılır. İlk işaret limana geçiş başlarken, ikincisi `L_Harbor` yüklendiğinde, sonuncusu yükleme ekranı kapandığında verilir.

   ```text
   PerfSentinel.StartCapture HarborEntry
   PerfSentinel.Bookmark HarborTravelStart
   PerfSentinel.Bookmark HarborMapLoaded
   PerfSentinel.Bookmark HarborScreenHidden
   PerfSentinel.StopCapture
   PerfSentinel.AnalyzeLastTrace
   ```

2. Ekip ölçümü inceler. Onaylanan kaydı Python betiğinde aynı `--baseline-dir` ve `--baseline-key` değerleriyle, bu kez `--update-baseline` seçeneğini açarak yeniden analiz eder. Aday sürümde aynı referans anahtarıyla karşılaştırma yapar ve referans güncellemeyi kapalı tutar. Rota ve kayıt süresi korunur.
3. **Extended Framework → PerfSentinel → Open Last Report** ile pano açılır. Örneğin P99 değeri 20 ms'den 24 ms'ye çıkmışsa pano **+4 ms ve %20 artış** gösterir. Proje sınırı %15 ise ilgili satırda aşım görünür. Bu örnekte P99 tüm geçerli kayda aittir. İşaretler arasındaki bölümün ayrı hesabı ikinci aşamadadır.
4. Kullanıcı P99 satırından kare dağılımına, en yavaş karelerden birine ve o sırada çalışan iş parçacıklarına geçer. Eksik veri varsa pano uygun profili ve gerekiyorsa yeniden başlatma adımını önerir.

### Uygulama sırası

1. [Python analizinde](../Scripts/perf_sentinel_analyze.py) `compare_baseline` ve `evaluate_ci_gates` sonuçlarını kullan. Referans P99 sıfırsa bugünkü hesap yüzde farkını sıfır gösteriyor. Bu durumda yüzde farkını `null` bırak ve mutlak farkı koru. Markdown raporunda da bu değerin sayıya çevrilmeden “hesaplanamadı” olarak gösterildiğini test et. [Rapor sözleşmesindeki](../Scripts/perf_sentinel_contract.py) `agent_overview.json` özetine bütçe, referans ve kanıt bağlantılarını geriye uyumlu alanlarla ekle. Tam metrik kayıtları `evidence.sqlite` içinde kalsın.
2. Mevcut Slate sekmesinde özeti arka planda oku. Son raporun yanında bir oturum seçici sun. Kullanıcı açtığı oturumu incelerken yeni rapor yayımlanırsa seçimi koru. Eski raporlarda mevcut `findings.json` görünümünü ve yeniden analiz seçeneğini sun.
3. [Editör sorgu servisi](../Source/UnrealExtendedPerfSentinelEditor/PerfSentinelAgentService.h) ve [salt okunur sorgular](../Scripts/perf_sentinel_query.py) üzerinden ayrıntıları istek üzerine getir. Her sayfada `report_generation_id` değerini denetle. Rapor yenilenirse eski yanıtı at ve kullanıcıya yenileme seçeneği göster. Sekme kapanırken bekleyen işleri iptal et.

**Teslim koşulu** aynı oturum için pano ve komut satırı raporunun ölçüm, birim, sınır ve karşılaştırma sonucunda uyuşmasıdır. Geçersiz referansla yüzde hesaplanmayacak. Gidiş dönüş süresi (RTT) için bir sınır tanımlanmışsa eksik ölçüm “ölçülemedi” olarak işaretlenecek ve denetim başarısız olacak. Her aşım ilgili gözleme veya karşılaştırmanın kaynak değerlerine kadar izlenebilecek. Bu aşama yeni çalışma zamanı kanalı açmayacak.

## 2. aşama · Tekrarlanabilir incelemeler

Önce [Framework planındaki](../../UnrealExtendedFramework/Docs/DevelopmentPlan.md) limana giriş örneğini tamamla. Oyun `InventorySync` beklemesini başlattığında ve bıraktığında kayda geçiş kimliğini taşıyan birer işaret eklesin. PerfSentinel, bekleme aralığını yavaş karelerle aynı zaman çizelgesinde göstersin.

Örneğin harita 1,2 saniyede yüklenmiş ve ekran geçişin başından 4,2 saniye sonra kapanmışsa kalan 3 saniyeyi ayrıca göster. Bu sürenin hangi kısmında envanterin beklendiğini ilgili işaretlerden hesapla. [Debug planındaki](../../UnrealExtendedDebug/Docs/DevelopmentPlan.md) aynı haritada takılma testinde harita yükleme alanı boş kalmalı. İsteğin bırakıldığına dair işaret yoksa yalnızca gözlenen süreyi göster. Zaman aşımını ancak Framework bu sonucu bildirdiyse etiketle.

### Kare süresi ve varlık yükleme

- İşaret çiftlerinden zaman aralıkları üret. Eşleşmeyen veya kaydın dışına taşan aralıkları eksik göster. Odak dışı kareleri ve kayıt öncesi geçmişi mevcut analizle aynı kurallara göre ayıkla.
- Aralık başına kare sayısı, P95, P99, takılma sayısı ve en pahalı CPU/GPU kapsamlarını göster. İç içe çağrıları sıralarken alt çağrılar çıkarıldıktan sonra kalan süreyi kullan.
- `LoadingStreaming` kaydında yükleme isteğini kimliği üzerinden paketlere bağla. Ana iş parçacığı süresini, asenkron işi, isteğin başlangıçtan bitişe süresini ve okunan baytları ayrı sütunlarda sun. Paralel işleri toplayarak oyuncunun bekleme süresini hesaplama.
- Örnek testte 18 ms ana iş ve 24 ms asenkron iş için toplam çalışma 42 ms, 65 ms süren isteğin geçen süresi ise 65 ms görünmeli. Zamanı doğrulanamayan paket belirli bir takılmaya bağlanmamalı.

### Bellek ve nesne ömrü

Isınmadan sonra aynı bölgeye üç giriş ve çıkış kaydet. Her çıkıştan sonra aynı bekleme aralığında tamamlanan GC olayını bul. Süreç belleğini, tahsislerdeki değişimi ve sınıf bazında canlı nesne sayısını ayrı eğrilerde göster. Örnek sayısı yetersizse veya sınıf yalnızca en büyük sınıflar listesinde ara sıra görünüyorsa eğilimi belirsiz bırak. Üç tur boyunca süren artış ayrıntılı inceleme önerisi doğursun. Kesin sızıntı teşhisi için ek kanıt gerekir. Tahsis incelemesi istenirse `MemoryLeak` profiliyle süreci baştan başlat.

### Çok oyunculu senaryo

İstemci ve sunucuda aynı deneme kimliğini, ayrı rolleri ve `Multiplayer` profilini kullan. [Telemetri API'si](../Source/UnrealExtendedPerfSentinel/PerfSentinelTelemetry.h) üzerinden tek bir etkileşim kimliğiyle istek, kabul ve istemcide uygulama aşamalarını kaydet. Süreçlerin saat farkı ve belirsizliği bilinmiyorsa yalnızca yerel süreleri ve aşama sırasını göster. RTT için bağlantı örneklerini kullan. Paket izindeki içerik maliyeti ile bağlantı sayaçları ayrı kalsın. Testte sıfırlanan sayaç bir aralığı geçersiz kılmalı, eksik aşama paket kaybı sayılmamalı.

## 3. aşama · İhtiyaca göre içerik incelemeleri

| Çalışma | İlk uygulanabilir adım | Kabul ölçütü |
| --- | --- | --- |
| Blueprint | Zamanlayıcıları çağrı sayısı ve kendi sürelerine göre sırala. Gerçek sınıf veya varlık bağlantısı için sağlayıcı verisi ya da sahip nesneyle `ReportMetric` kullan. | Tek ipucu `BP_` önekiyse eşleşme aday olarak işaretlenir. Doğrulanmış varlık yolu varsa editörde açılabilir. |
| Shader ve materyal | Editörde derleme kuyruğunu, paketli oyunda grafik işlem hattı durumu (PSO) oluşturma olaylarını takılma zamanlarıyla eşleştir. | Aynı sahnenin soğuk ve sıcak önbellek ölçümleri ayrılır. Materyal kimliği yoksa belirli bir materyale GPU süresi yazılmaz. |
| Cook boyutu | Derleme hattının sağlayabildiği paket ve parça boyut listesini çevrimdışı içe aktar. Platform, sıkıştırma ve paketleme ayarlarını sakla. | Eklenen, kaldırılan ve büyüyen paketlerin farkları kaynak listeyle tutar. Ortak paketler genel toplamda bir kez sayılır. Sıkıştırılmış boyut bilinmiyorsa alan boş kalır. |
| World Partition | Hücre kimliğiyle istek, yüklenme, etkinleşme ve çıkarılma zamanlarını isteğe bağlı kaydet. İki sabit rota üzerinde dene. | İstekten etkinleşmeye süre yalnızca eşleşen olaylardan hesaplanır. Hücre kimliği bulunmayan kayıtta seviye görünümü korunur. |

## Bütçeler, veri kalitesi ve gizlilik

[Bütçe profillerinde](../Source/UnrealExtendedPerfSentinel/PerfSentinelSettings.cpp) `Packaged60` için kare hedefi 16,67 ms, takılma eşiği 25 ms. [Varsayılan ayarlarda](../Source/UnrealExtendedPerfSentinel/PerfSentinelSettings.h) P99 gerileme sınırı %15, takılma sınırı dakikada 3, bellek artış sınırı 200 MiB. Bunları hedef cihazda tekrarlanan ölçümlerle gözden geçir. Ağ sınırlarında sıfır ilgili denetimi kapatır. CI kapalıyken sonuçlar öneri olarak gösterilsin.

Yeni toplayıcıları aynı rotada açık ve kapalı olarak ölç. [Toplayıcı zamanlayıcısı](../Source/UnrealExtendedPerfSentinel/PerfSentinelCollector.cpp) varsayılan olarak 2 ms ve 256 satırlık bütçe kullanıyor. Uzun süren tek bir çağrıyı yarıda kesemediği için taramaları parçalara böl. Ertelenen işleri, atılan örnekleri ve kesilen listeleri raporla. Eksik değeri `null`, gerçek gözlemle ölçülen sıfırı `0` olarak sakla.

Paylaşılabilir özete yalnızca izin verilen alanları al. Hesap kimliği, erişim anahtarı, bağlantı adresi, yerel dosya yolu ve istek gövdesini dışarıda tut. Ham izler, ekran görüntüleri ve günlükler yerelde kalsın. Paylaşım testinde örnek gizli değerlerin özete geçmediğini doğrula.

## Modül sınırları ve doğrulama

[Framework](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/Loading/EFLoadingScreenSubsystem.h) yükleme ve oyun yaşam döngüsünü yönetir. [Debug](../../UnrealExtendedDebug/README.md) bugün canlı gözlemleri sunuyor. Önerilen senaryo adımlarını da aynı araç çalıştıracak. PerfSentinel kanıt toplar, analiz eder ve raporlar. Proje bu araçları birlikte kullanıyorsa işaretleri ve kimlikleri mevcut telemetri çağrılarıyla iletir. [Mevcut iki modül](../UnrealExtendedPerfSentinel.uplugin) korunur. Yeni eklenti veya zorunlu bağımlılık eklenmez.

- [Python testlerini](../Scripts/tests/test_perf_sentinel_analyze.py) eklentinin `Scripts` dizininde `python -m unittest discover -s tests` ile çalıştır. Uyuşmayan donanım, sıfır referans, bozuk rapor, değişen rapor kimliği ve ölçülemeyen bütçe örneklerini ekle.
- UE 5.6 ve 5.8'de Editor ve Development Game derlemelerini al. [Ayar testlerini](../Source/UnrealExtendedPerfSentinel/PerfSentinelSettingsTests.cpp) `PerfSentinel.Settings` filtresiyle çalıştır. Paketli oyunda kayıt alıp aynı motor sürümündeki editörde analiz et.
- UE 5.6'da nesne anlık görüntüleri ve çağrı yığını örnekleri için `not_applicable` durumunu doğrula. UE 5.8'de sağlayıcıların veri ürettiği ve erişilemediği durumları ayrı dene. [ToolsetRegistry entegrasyonu](../Source/UnrealExtendedPerfSentinelEditor/UnrealExtendedPerfSentinelEditor.Build.cs) olmadan da pano çalışmalı.
