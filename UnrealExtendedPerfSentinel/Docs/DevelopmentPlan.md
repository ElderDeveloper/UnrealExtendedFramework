# Unreal Extended PerfSentinel geliştirme planı

Ana menüden limana geçiş son sürümde yavaşladı mı? Hangi kareler takıldı ve o sırada hangi işler çalışıyordu? [Rapor sekmesinde](../Source/UnrealExtendedPerfSentinelEditor/PerfSentinelReportView.cpp) önce ilgili kaydı seç. Bütçeden ölçümün kaynağına, takılan kareden iş parçacıklarına geçebilirsin.

**Uygulama durumu.** Üç aşamanın kodu ve çevrimdışı testleri hazır. [İncelemeler](../Scripts/perf_sentinel_studies.py) işaretleri, yavaş kareleri, yükleme isteklerini ve sınıf sayımlarını işliyor. [PlanTrial kaydı](../../Tests/PluginPlans/Verification.md#perfsentinel) gerçek liman izindeki ölçümleri ve kapsam sınırlarını gösterir. Çalışma zamanı maliyeti için odaklı ön plan ölçümü hâlâ gerekli.

- [x] UE 5.6.1 ve 5.8.4'te `PerfSentinel.Settings`, `PerfSentinel.Analysis` ve Foundation varlık telemetrisi grubundaki yedi editör testi geçti.
- [x] UE 5.6.1'de gerçek oyun izini aynı sürümde çözümle. Desteklenmeyen iki sağlayıcı ve ağ örneklerinde `raw_ping_ms` alanının yokluğu doğrulandı.
- [x] UE 5.8.4 editör oyununda D3D12, Win64 Development paketinde D3D11 kayıtlarını aynı sürümde çözümle. İşaretler, metrikler ve varlık istekleri eşleşti. `objects` ve `stack_samples` sağlayıcıları erişilebilirken sıfır örneğin ölçüm sayılmadığı doğrulandı.
- [x] `FCPUTime` yüzdelerini 16 mantıksal çekirdekte doğrula. Eski kayıtta ters yazılan iki alanı çözümleyici ayırdı. Yeni editör kaydı tüm işlemciye göre %29,96 ve tek çekirdeğe göre %479,32 bildirdi.
- [ ] UE 5.8.4 Win64 Development paketinde D3D12 kaydından sonra sürecin neden 777003 ile kapandığını belirle. Aynı koşuda çalıştırıcının sıfır dönmesi ve [iz denetiminin](../../Tests/PluginPlans/analyze_inventory.py) geçmesi gerekiyor.

## Bugün elimizde ne var?

| Alan | Mevcut yetenek | Açık kalan soru |
| --- | --- | --- |
| Çalışma zamanı | [Runtime Monitor](../Source/UnrealExtendedPerfSentinel/PerfSentinelRuntimeMonitor.cpp) kare ve sayaç örnekleri alıyor. [Olay kaydedici](../Source/UnrealExtendedPerfSentinel/PerfSentinelEventRecorder.cpp) harita geçişlerini, seviye değişimlerini ve çöp toplama (GC) olaylarını kaydediyor. | Aynı rotanın hangi bölümünde performans geriledi? |
| Varlıklar ve bellek | [TraceServices çözümleyicisi](../Source/UnrealExtendedPerfSentinelEditor/PerfSentinelAnalyzeCommandlet.cpp) sağlayıcıların sunduğu paket yüklerini, dosya işlemlerini ve bellek tahsislerini çıkarıyor. Çalışma zamanı sayaçları sınıf sayılarını izliyor. | Bölgeden çıkıp geri döndükten sonra hangi sınıflar büyümeye devam ediyor? |
| Ağ | [Bağlantı örnekleyicisi](../Source/UnrealExtendedPerfSentinel/PerfSentinelNetworkSampler.cpp) gecikme, trafik, kayıp ve güvenilir iletilerde birikmeyi ölçüyor. Ağ izi, içeriğin bit maliyetini gösteriyor. | Bir etkileşimin hangi aşamasında gecikme oluştu? |
| Blueprint, shader ve materyal | [Rapor özeti](../Scripts/perf_sentinel_brief.py) zamanlayıcı adlarından olası takılma nedenlerini sınıflandırıyor. [Runtime Monitor](../Source/UnrealExtendedPerfSentinel/PerfSentinelRuntimeMonitor.cpp) derleme kuyruğunu ve PSO önbelleğine ilişkin verileri topluyor. | Maliyet hangi Blueprint işlevine veya materyale güvenle bağlanabilir? |
| Cook boyutu ve World Partition | Cook listeleri karşılaştırılabiliyor. Proje, hücre olaylarını kimlikleriyle bildirebiliyor. | Yeni sürümde hangi içerik büyüdü ve hangi hücre geç hazırlandı? |
| Raporlama | [Slate rapor sekmesi](../Source/UnrealExtendedPerfSentinelEditor/PerfSentinelReportView.cpp) ilk açılışta en yeni raporu seçiyor. P99, takılmalar, kapsam uyarıları, ağ özeti, bulgular ve CI sonucu görülebiliyor. | Aşım görülen ölçümden hangi kareye ve iş parçacığına gidilmeli? |

## 1. aşama · Performans panosu

**Extended Framework → PerfSentinel → Open Last Report** ile panoyu aç. İlk kutuda rapor klasörünün kısa adı, ikinci kutuda ölçümler ve kanıt tabloları yer alır. P99, karelerin yaklaşık yüzde 99’unun altında kaldığı süredir. P99, dakika başına takılma, bellek değişimi veya ağ ölçümüne basıp **Evidence** üzerinden kaynak satırlarına geç. **Dashboard** düğmesi özete döner. **Refresh** yeni kaydı listeye ekler. Açık oturum mevcutsa seçili kalır.

- **hitch_details** içinde bir kareyi genişlet. CPU ve GPU sürelerinin en yüksek olduğu kapsamları incele. **All retained thread scopes for this frame** düğmesiyle aynı kareye ait kaydedilmiş kapsamları getir. Süreler, başka iş parçacıklarındaki bağımlılıkları kanıtlamaz.
- **Previous / Next** aynı rapor sürümündeki sayfalar arasında ilerler. Analiz değişti uyarısında **Refresh** kullan. Sekme kapanırken bekleyen sorgu iptal edilir.
- Eski kayıtların en fazla 32 MiB boyutundaki `findings.json` dosyası arka planda okunur. **Analyze trace…** ile izi yeniden seçerek eksik incelemeleri üret. JSON ve SQLite ayrıntıları yerelde kalır.

### Örnek kayıt · L_Menu → L_Harbor

1. Referans sürümde ısınmayı tamamla. [Konsolda](../Source/UnrealExtendedPerfSentinel/PerfSentinelConsoleCommands.cpp) kayıt başlamadan önce `PerfSentinel.SetRunContext <RunId> <ProcessRole> [BuildId]` ile bağlamı ayarla. Her test çalıştırmasında yeni bir `RunId` üret. Karşılaştırılacak sürümlerde senaryo adı, rota, süre, rol, donanım ve kayıt profili aynı kalsın.
2. Aşağıdaki örnekte proje, harita geçişi başlarken, harita yüklendiğinde ve ekran kapandığında ilgili işareti verir. `I1` projenin aynı süreçteki oyun örneğine verdiği kısa numara, `A1` ilk deneme, `T7` o `GameInstance` içindeki geçiş kimliğidir. Her denemede aynı öneki yalnızca o geçişin olaylarında kullan.

   ```text
   PerfSentinel.SetRunContext HarborRun041 standalone build041
   PerfSentinel.SetCaptureProfile Standard
   PerfSentinel.StartCapture HarborEntry
   PerfSentinel.Bookmark I1_A1_T7_HarborTravelStart
   PerfSentinel.Bookmark I1_A1_T7_InventorySyncStart
   PerfSentinel.Bookmark I1_A1_T7_HarborMapLoaded
   PerfSentinel.Bookmark I1_A1_T7_InventorySyncEnd
   PerfSentinel.Bookmark I1_A1_T7_HarborScreenHidden
   PerfSentinel.StopCapture
   ```

3. Editördeki kaydı `PerfSentinel.AnalyzeLastTrace` ile analiz et. Paketlenmiş Development oyunundan `.utrace`, `.metadata.json` ve eşlik eden dosyaları geliştirme makinesine taşı. Üst verideki dosya yollarının yeni konumda çözüldüğünü doğrula. Aynı motor sürümündeki editörde **Extended Framework → PerfSentinel → Analyze Existing Trace…** seçeneğini kullan. [Analiz çalıştırıcısı](../Source/UnrealExtendedPerfSentinel/PerfSentinelPythonRunner.cpp) TraceServices verisini editör üzerinden çıkarır. TraceServices verisi eksikse çalışma zamanı ölçümleriyle sınırlı bir rapor üretilebilir. Panoda kullanılan kaynağı ve eksik sağlayıcıları göster.
4. Analiz tamamlanınca **Extended Framework → PerfSentinel → Open Last Report** ile raporu aç. P99 değeri 20 ms’den 24 ms’ye çıktıysa panoda **+4 ms ve %20 artış** ve %15 sınırının aşıldığını görmelisin. Bu denetim kaydın tamamını kapsar. İşaretler arasındaki ölçümler için **transition_phases** tablosunu seç.

### Referans ve sürekli entegrasyon (CI)

[Python analizi](../Scripts/perf_sentinel_analyze.py) için referans ve adayda aynı `--baseline-dir` ve `--baseline-key HarborEntry` değerlerini açıkça ver. Editör son oturumda senaryo adını, yeniden açılan izde yanındaki `.metadata.json` dosyasının `scenario` alanını kullanıyor. Senaryo belirlenemiyorsa rapor üretilir, referans okuma ve yazma kapatılır. CI açıkken zorunlu referans denetimi başarısız olur. Her kaydın kendi `--trace`, `--metadata`, `--native-evidence` ve `--out` yollarını ver. `--frame-budget-ms` ve `--hitch-threshold-ms` değerlerini sabit tut. Takılma eşiği, TraceServices çözümlemesinde kullanılan değerle eşleşsin.

| Çalıştırma | Beklenen sonuç |
| --- | --- |
| Onaylanmış referans | Bağlamı ve örnekleri doğrulayıp `--update-baseline` ile kaydet. İlk kayıtta `--ci` kapalı kalsın çünkü denetim mevcut bir referans gerektirir. |
| Aday | `--ci` ile karşılaştır. CI çalıştırmasında tüm denetimler geçse ve `--update-baseline` verilse bile referans korunur. Başarıda çıkış kodu `0`, başarısız denetimde `10` bekle. Kod `10` olduğunda üretilen raporu da sakla. |
| Etkileşimli inceleme | CI kapalıyken `advisory_all_passed` ve tekil denetimleri kullan. Bu durumda `ci.passed` her zaman doğrudur. |
| Çakışan anahtar | `Harbor Entry` ve `Harbor_Entry` aynı dosya adına dönüşür. İkinci kayıtta güncelleme açık olsa bile uyumsuz bağlam ilk referansı değiştirmez. Özette `regression.baseline_updated` değeri `false` kalır. |

Her rol, platform ve motor sürümü için ayrı referans dizini kullan. Normal liman girişini `HarborEntry` ile kaydet. `InventorySync` yanıtının bilerek kesildiği denemeye ayrı bir senaryo adı ver. Debug beklenen zaman aşımını doğrulasa bile bu kaydı başarılı geçişin referansı olarak kullanma.

### Uygulama sırası

1. **Uygulandı.** [Rapor sözleşmesindeki](../Scripts/perf_sentinel_contract.py) `agent_overview.json` özetinde `budgets`, `regression` ve `ci` alanları bulunuyor. Referans anahtarı dosya yolu olmadan aktarılıyor. Ayrıntılı ölçümler `evidence.sqlite` içinde kalıyor.
2. **Uygulandı.** Komut satırı ile [rapor sorgusu](../Scripts/perf_sentinel_query.py) ortak karşılaştırma kurallarını kullanıyor. Slate bütçe değerlendirmesini rapordan okuyor. CI kapalıyken öneri niteliğindeki kontroller ayrı gösteriliyor.
3. **Uygulandı.** Slate arka planda `agent_overview.json` içindeki `dashboard` alanını okutur. Oturum seçimi klasör adına dayanır.
4. **Uygulandı.** [Editör sorgu servisi](../Source/UnrealExtendedPerfSentinelEditor/PerfSentinelAgentService.h) üzerinden her sayfaya önceki `report_generation_id` değeri `expected_generation_id` olarak iletilir. `analysis_in_progress` yanıtında arayüz yenileme ister.

### İlk sürümün kabul testleri

[Python testleri](../Scripts/tests/test_perf_sentinel_analyze.py) yapay kayıtları kullanır. Editör tarafında [referans anahtarı testi](../Source/UnrealExtendedPerfSentinel/PerfSentinelAnalysisTests.cpp) ve rapor satırları için `Automation RunTests PerfSentinel.Analysis` çalıştır. Motor sürümlerindeki gerçek kayıtları ayrıca doğrula.

| Deneme | Düzeltme öncesi | Kabul koşulu |
|---|---|---|
| Diğer bütçeler geçerken referans P99 değeri 0 ms, aday 78,8 ms | Analiz %0 artış veriyor ve CI başarılı oluyor. | Mutlak fark +78,8 ms kalır. Yüzde JSON'da `null`, Markdown ve Slate'te “hesaplanamadı” olur. Etkin P99 denetimi başarısız olur. |
| Aynı aday önce `HarborEntry`, sonra dosya adını temsil eden `TraceFile123` anahtarıyla karşılaştırılıyor. | İlk anahtarda referans bulunuyor. İkincisinde `missing` ve çıkış kodu `10` alınıyor. | Editördeki iki analiz yolu aynı açık senaryo anahtarını kullanabilir. Anahtar bilinmiyorsa karşılaştırma yapılamadığı gösterilir. |
| Ağ örneği olmayan, diğer zorunlu alanları tam `standalone` kaydı | Dosya karşılaştırması bağlamı kabul ediyor. İki raporun karşılaştırması bağlantı yükü arıyor. | Tek oyunculu CPU karşılaştırması iki yolda da geçerli olur. Ağ rolleri için ölçülmüş bağlantı yükü aranır. |
| UE 5.6 biçiminde `objects` ve `stack_samples` için `not_applicable` veriliyor, ilgili kanallar isteniyor. | `build_coverage_manifest` iki sağlayıcıyı da `missing` olarak raporluyor. | Sağlayıcı durumu korunur. Toplayıcı kataloğu `unsupported` gösterir. Desteklenmeyen sağlayıcılar kayıp veri listesine girmez. |

**Panoda ayrıca doğrulanacaklar**

- Pano ve komut satırı raporunda aynı ölçüm, birim, kaynak, sınır ve sonuç görünür. Her aşım kaynak değerlerine kadar izlenebilir. Eksik veya uyumsuz referans, hesaplanamayan P99 gerilemesi ve etkin RTT sınırında eksik ölçüm CI denetimini geçemez.
- Kare dağılımında öncelik izdeki oyun karelerine, sonra çalışma zamanındaki tam kare akışına verilir. Yalnızca seyrek örnekler varsa dakika başına takılma oranı boş kalır. Takılma anında alınan ek örnekler P99 hesabına katılmaz.
- Yeni çalışma zamanı kanalı açılmadan yavaş kareden ilgili iş parçacıklarına geçilir. Çözümleyici en fazla 200 takılma aralığının ayrıntısını tutuyor. Kırpılmış veya kaydedilmemiş karelerde ayrıntının eksik olduğu belirtilir.

## 2. aşama · Tekrarlanabilir incelemeler

[Framework planındaki](../../UnrealExtendedFramework/Docs/DevelopmentPlan.md) liman geçişinde proje, `InventorySync` isteğini başlatırken ve bırakırken aynı `I1_A1_T7` önekiyle işaret versin. Yerleşik profiller `bookmark` kanalını ister. Özel profilde kanalı ayrıca seç ve kayıtta etkinliğini doğrula. Örnek işaret izde `PerfSentinel: I1_A1_T7_HarborMapLoaded` olarak saklanır. `findings.json` ilk 200 işareti içerdiğinden eşleştirmede `evidence.sqlite` içindeki `bookmarks` tablosunu kullan.

**transition_phases**. Harita 1,2 saniyede yüklenip ekran 4,2 saniyede kapanırsa yükleme sonrası 3 saniyeyi ayrıca göster. Envanter bekleyişinin bu aralıkla kesişimini hesapla. Eşzamanlı başka engeller olabilir. [Debug planındaki](../../UnrealExtendedDebug/Docs/DevelopmentPlan.md) tek haritalı denemede harita yükleme alanını boş bırak. Bitiş işareti eksikse yalnızca gözlenen süreyi ver. Yalnızca Framework zaman aşımı bildirdiğinde `I1_A1_T7_FrameworkTimeout` işaretini gönder. Tek haritalı denemede seyahat ve harita işaretlerini atla. Bu durumda `same_map` süresi `InventorySyncStart` ile başlar. Açık kalan bekleyişin kesişimi ve gözlenmeyen harita süresi boş kalır. Çakışan işaretler `conflicting_markers` olarak görünür. Seyahat başladıktan sonra harita yükleme işareti gelmezse `missing_map_loaded` bekle.

### Kare süresi ve varlık yükleme

`transition_phases` için analiz tam işaret dizisini kullanır. Aynı dizi `evidence.sqlite` içine yazılır. **load_request_costs** satırında geçen süre, ana ve asenkron iş parçacıklarındaki çalışma, serileştirilen baytlar ve paket kapsamı bulunur. **Packages for this request** ile paketlere in. Aşağıdaki durumları gerçek bir kayıtta da doğrula.

- Son `PerfSentinel.CaptureStart` ile onu izleyen `PerfSentinel.CaptureStop` arasındaki işaretleri aynı oyun örneği, deneme ve geçiş içinde eşleştir. Eksik veya çelişkili çiftleri işaretle. Odağın kaybolduğu aralıklarla kesişen kareleri hariç tut. Kareyi başlangıç zamanına göre tek bir aralığa ata.
- Kare sayısını, P95, P99 ve takılma sayısını hesapla. Saklanan takılmalarda CPU/GPU kapsamlarını alt çağrılar çıkarıldıktan sonra kalan süreyle sırala. Mevcut oturum toplamlarından tek bir aşamanın maliyeti çıkarılamaz.
- `LoadingStreaming` kaydında `package_loads.request_id` ile `load_requests.id` alanlarını eşleştir. Serileştirilen bayt sayısını (`serialized_bytes`) dosya okuma maliyetinden ayrı göster. `export_limits` nedeniyle paketler eksikse toplamı kısmi işaretle.
- [Örnek testte](../Scripts/tests/test_perf_sentinel_analyze.py) ana iş parçacığında 18 ms ve asenkron yüklemede 24 ms, toplam 42 ms çalışma ve 65 ms geçen süre görünmeli. İstek üç paket bildiriyor, örnekte bir paket var. Pano “1/3 paket” göstermeli. Zamanı doğrulanamayan paketi belirli bir takılmaya bağlama.

### Bellek ve nesne ömrü

**phase_memory** süreleri ortak saate dönüştürülen fiziksel bellek örneklerini gösterir. **class_trends** için sınıf sayımlarını ve motor olaylarını aç. Aynı seviyeye giriş ve çıkışı üç kez tekrarla. Her çıkıştan sonra GC tamamlanıp yeni sınıf sayımı bitene kadar bekle. Örneğin sayım aralığını 5 saniye, `Post GC Window Seconds` değerini 30 saniye seç. Komut satırında aynı pencere `--post-gc-window-seconds 30` ile ayarlanır. Sayaç takibinde `investigate_growth` ayrıntılı inceleme önerir. Eksik sayımda sonuç `inconclusive` olur. En sık görülen sınıflar listesinden düşen bir sınıfı sıfır sayma. Büyüme karşılaştırmasında yalnızca her sayımda görülen sınıfları kullan. Harita değiştiğinde önceki dünyanın sayımını bırak.

Panoda önce `allocation_summary.growth_bytes`, bu yoksa en az iki fiziksel süreç belleği örneğinin son ve ilk değer farkı kullanılsın. Tahsis özeti iz genelini kapsar. Aşama bazlı eğri için zaman damgalı ölçümler gerekir. Tahsis ayrıntısı için `MemoryLeak` profilinin başlangıç parametreleriyle süreci yeniden başlat.

Isınmadan sonra aynı bölgeye üç kez girip çık. Her çıkıştan sonra aynı süre içinde tamamlanan GC olayını ve ardından biten sınıf sayımını bul. Sayım tamamlanmamışsa veya sınıf en büyükler listesinde aralıklı görünüyorsa eğilimi belirsiz bırak. Üç tur boyunca süren artış ayrıntılı inceleme önerisi doğursun. Kesin sızıntı teşhisi için ek kanıt gerekir.

### Çok oyunculu senaryo

**telemetry_events** içindeki bir işleme gir ve **Same occurrence across processes** düğmesine bas. **Run timeline** aynı çalıştırmada gözlenen aşamaları oturum ve yerel zaman sırasıyla gösterir. `local_delta_ms` yalnızca aynı oturumdaki aynı süreç ve istek için hesaplanır. Süreçler arasında süre türetilmez. **runtime_network_samples** bağlantı örneklerini, **network_content_costs** serileştirilen kapsamları, **Metrics** içindeki `transport.*` kayıtları uygulama verisini gösterir.

İstemci ve sunucuyu ayrı süreçlerde, ortak `RunId`, ayrı roller ve `Multiplayer` profiliyle çalıştır. [Telemetri API’sindeki](../Source/UnrealExtendedPerfSentinel/PerfSentinelTelemetry.h) `NewOccurrenceId` ile her ağ isteğine ayrı GUID üret. Oyun bu kimliği iletsin. İstek, sunucu kabulü ve istemcide uygulama adımlarını `ReportGameplayStage` ile kaydet. [Ortak zaman çizelgesinde](AgentPerformanceWorkflow.md#shared-multiplayer-context) saat farkı veya belirsizliği bilinmiyorsa yalnızca yerel süreleri ve aşama sırasını göster. Eksik aşama paket kaybı sayılmasın. Sıfırlanan sayaç ilgili ölçüm aralığını geçersiz kılsın. Paket izindeki bit maliyetini, bağlantı sayaçlarını ve uygulamanın bildirdiği veri boyutunu ayrı göster. RTT sınırını bağlantı örneklerindeki en yüksek `avg_rtt_ms` değeriyle denetle.

## 3. aşama · İhtiyaca göre içerik incelemeleri

| İnceleme | Gerekli veri ve kullanım | Sonucun sınırı |
| --- | --- | --- |
| Blueprint | **timer_costs** içinde kendi süresine veya çağrı sayısına göre sırala. Oyun iş parçacığında `ReportMetric` çağrısına sahibi ekle. **blueprint_owners** gerçek sahipleri gösterir. | `BP_` adı bir adaydır. **Open asset** yalnızca açıkça kaydedilmiş ve geçerli `/Game/` varlıklarında sunulur. |
| Shader ve materyal | Kayda başlamadan önce `Pipeline Cache State` için Cold veya Warm seç. **pipeline_activity**, shader kuyruğunu, PSO kapsamlarını ve proje tarafından tamamlanınca `ReportPipelineStateCreated` ile bildirilen süreleri takılmalarla eşleştirir. | Ayar önbelleği temizlemez. CLI seçeneği `--cache-state cold` veya `--cache-state warm` değerini alır. Kimliği bildirilmeyen bir materyale GPU süresi yazılmaz. |
| Cook | [Paket ve parça listelerini](CookManifest.md) ayarlardaki `Cook Manifest` ve `Baseline Cook Manifest` alanlarına ver. CLI karşılığı `--cook-manifest current.json --baseline-cook-manifest previous.json`. **cook_packages** ve **cook_chunks** sonuçlarını incele. | Platform, sıkıştırma ve paketleme ayarları eşleşmelidir. Ortak paket genel toplamda bir kez sayılır. Bilinmeyen sıkıştırılmış boyut boş kalır. |
| World Partition | Her ziyaret için `NewOccurrenceId` üret. `ReportWorldPartitionCell` ile aynı kimlik, rota, hücre ve sırasıyla Requested, Loaded, Activated, Removed aşamalarını bildir. İki farklı rotayı **world_cells** içinde karşılaştır. | İstek ve etkinleşme çiftiyle süre hesaplanır. Kimlik yoksa **runtime_engine_events** içindeki seviye olayları kullanılabilir. |

## Bütçeler, veri kalitesi ve gizlilik

[Bütçe profillerinde](../Source/UnrealExtendedPerfSentinel/PerfSentinelSettings.cpp) varsayılan `Packaged30` için kare hedefi 33,33 ms, takılma eşiği 50 ms. `Packaged60` için bu değerler 16,67 ms ve 25 ms. [Varsayılan ayarlarda](../Source/UnrealExtendedPerfSentinel/PerfSentinelSettings.h) P99 gerileme sınırı %15, takılma sınırı dakikada 3, bellek artış sınırı 200 MiB. Ağ sınırlarında sıfır ilgili denetimi kapatır.

Yeni toplayıcıları aynı rotada açık ve kapalı olarak ölç. [Toplayıcı zamanlayıcısı](../Source/UnrealExtendedPerfSentinel/PerfSentinelCollector.cpp) varsayılan olarak 2 ms ve 256 metrik alanı bütçesi kullanıyor. Uzun süren tek bir çağrıyı yarıda kesemediği için taramaları parçalara böl. Ertelenen işleri, atılan örnekleri ve kesilen listeleri raporla. Eksik değeri `null`, gerçek gözlemle ölçülen sıfırı `0` olarak sakla.

Her analiz `share_summary.json` oluşturur. Bu dosya yalnızca sabit alan adlarıyla sayısal ölçümleri ve denetim sonuçlarını içerir. Hesap kimliği, erişim anahtarı, bağlantı adresi, yerel dosya yolu ve istek gövdesini dışarıda tut. Ham izler, ekran görüntüleri ve günlükler yerelde kalsın. Paylaşım testinde örnek gizli değerlerin özete geçmediğini doğrula.

## Modül sınırları ve doğrulama

[Framework](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/Loading/EFLoadingScreenSubsystem.h) yükleme ve oyun yaşam döngüsünü yönetir. [Debug](../../UnrealExtendedDebug/Source/ExtendedDebug/Public/EDbgSubsystem.h) bugün canlı gözlemleri sunuyor. Senaryoları aynı araç çalıştırıyor. [PlanTrial](../../Tests/PluginPlans/README.md) üç eklentiyi aynı test projesinde kullanır. PerfSentinel kanıt toplar, analiz eder ve raporlar. Proje bu araçları birlikte kullanıyorsa işaretleri ve kimlikleri mevcut telemetri çağrılarıyla iletir. [Mevcut iki modül](../UnrealExtendedPerfSentinel.uplugin) korunur. Yeni eklenti veya zorunlu bağımlılık eklenmez.

- [x] [Python testlerini](../Scripts/tests/test_perf_sentinel_analyze.py) eklentinin `Scripts` dizininde `python -m unittest discover -s tests` ile çalıştır. [37 test geçti](../../Tests/PluginPlans/Verification.md). [İnceleme testleri](../Scripts/tests/test_perf_sentinel_studies.py) yapay kayıtlarda bozuk raporu, sürüm değişimini, gizlilik sınırını ve inceleme türlerini kapsar.
- UE 5.6 ve 5.8'de Editor ve Development Game derlemelerini al. [Ayar testlerini](../Source/UnrealExtendedPerfSentinel/PerfSentinelSettingsTests.cpp) `PerfSentinel.Settings` filtresiyle çalıştır. Paketli oyunda kayıt alıp aynı motor sürümündeki editörde analiz et.
- UE 5.6’da yukarıdaki sağlayıcı denetimini gerçek bir iz üzerinde tekrarla. Ağ örneklerinde `raw_ping_ms` bulunmadığını doğrula. UE 5.8’de sağlayıcıların veri ürettiği ve erişilemediği durumları ayrı dene. [ToolsetRegistry entegrasyonu](../Source/UnrealExtendedPerfSentinelEditor/UnrealExtendedPerfSentinelEditor.Build.cs) olmadan da pano çalışmalı. UE 5.8 derleme kuralı sürümü, motor eklentisinin tanım dosyasını ve ek kaynak dizinini denetliyor. Motor eklentisinin bulunmadığı kurulumda bağımlılığın gerçekten devre dışı kaldığını derlemeyle doğrula.
