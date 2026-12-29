# Localization Workbench

[Güncel Slate editörü, kurulum ve test rehberi](README.md) · [Widget yerleşim profilleri](LayoutProfiles.md)

**Unreal Extended Framework • Ürün ve uygulama planı**<br>
Kod tabanı `20c61db` · Tasarım önerisi 1.0

[PDF planı](Localization-Workbench.pdf) · [Etkileşimli HTML prototipi](Localization-Workbench.html) · [Tam boy ekran görüntüsü](Localization-Workbench.png)

GitHub’da HTML dosyasını açıp **Download raw file** ile indirin. Dosyayı tarayıcıda açtığınızda örnek proje çevrimdışı çalışır. Prototip Unreal Engine’e bağlanmaz.

![Localization Workbench’te görev metinleri, çeviri editörü ve HUD önizlemesi](Localization-Workbench.png)

## Önce hangi sorunu çözelim?

İlk teslimatın hedefi, dil veya dosya değişse bile çevirmenin son düzenlemesini kaybetmemesi. Taslak üretimini ve dış servisleri bu güvence üzerine kurun.

### Mevcut uygulamanın sınırları

| Alan | Bugünkü davranış | Önerilen ilk değişiklik |
| --- | --- | --- |
| Kayıt | Kaydet inceleme dosyasını da yazar. Ancak yalnızca yorum veya durum değiştiğinde bekleyen değişiklik işareti görünmeyebilir. | Hücre tamponunu, çeviriyi ve inceleme kaydını aynı değişiklik listesine alın. Yalnızca gereken dosyaları yazın. |
| Oturum | Yeni hedef açılmadan eskisi kapanıyor. Önceki doğrulama sonuçları ve satır başvuruları kalabiliyor. | Yeni hedefi geçici oturumda yükleyin. Başarıda seçim, hatalar ve bekleyen işler birlikte yenilensin. |
| Kilit | Toplu inceleme işlemi kilitli kaydın durumunu değiştirebiliyor. Bazı düzeltmeler inceleme onayı da veriyor. | Tekil ve toplu her yazma yolunda aynı kilit denetimi çalışsın. İnsan onayı ayrı bir komut olsun. |
| Aktarım | Gather farkı diske yazıldıktan sonra hesaplanıyor. PO içe aktarma özeti dolu satır sayısına dayanıyor. | İzole çalışma kopyasında fark çıkarın. Değişen, atlanan ve çakışan satırları tek tek gösterin. |
| Sağlayıcı | Sağlayıcı arayüzü var. Panel uygun ilk sağlayıcıyla eşzamanlı çalışıyor. | Proje izni, veri önizlemesi, tahmin ve iptal ekleyin. Çevrimdışı çalışma tüm temel işlevleri korusun. |

> **Başarı ölçütü**<br>
> Bir çevirmen yalnızca not ekleyip hedef değiştirirse üç seçeneği görmeli. Kaydet notu korur, Vazgeç geçişi iptal eder, Değişiklikleri at son kaydı geri getirir. Bu üç yol otomasyonla doğrulanmalı.

### Korunacak yetenekler

Mevcut sekme hedef kurulumunu, dil bazlı tabloyu, karşılaştırmayı, kullanım yerine gitmeyi ve Unreal araçlarıyla PO işlemlerini zaten sunuyor. Yeni editör bu işlevleri aynı komutlar altında toplamalı.

### Bu belge nasıl okunur?

Önce ekranı ve günlük akışı inceleyin. Ardından veri ve yayın kurallarına, uygulama sırasına ve testlere geçin. Son bölümdeki bağlantılar incelenen kaynak satırlarına gider.

## Bir metni oyun içinde değerlendirmek

Örnekte görev, envanter, diyalog, arayüz ve sistem metinleri aynı kuyrukta. Sağ paneldeki HUD, seçili metnin oyuncuya nasıl görünebileceğini gösterir.

**1. İşi daralt**<br>
Sol panelde Görevler’i seçin. Ctrl+K ile GatherShards anahtarını arayın. Ortadaki liste kaynak, çeviri ve durumu aynı satırda gösterir. Kayıt kapsamı tüm dillerdir.

**2. Bağlamı kontrol et**<br>
Karşılaştır ile Almancayı açın. Sözlükte moon shard karşılığını inceleyin. Sahneyi büyütüp Değer alanını 12 yapın. Oyuncu “12 ay parçası topla” ifadesini görmeli.

**3. Hatayı düzelt ve doğrula**<br>
F7 ile UI.ClimbPrompt satırına atlayın. “Tırmanmak için {Key} tuşuna bas” yazın. Biçim hatası kalkınca Ctrl+Enter ile onaylayın ve Ctrl+S ile değişikliği inceleyin.

> **Örneği açmak için**<br>
> Localization-Workbench.html dosyasını indirip güncel bir tarayıcıda açın. Veriler örnektir. Depolama kapalıysa değişiklikler yalnızca açık sekmede tutulur. Sağ üstteki üç noktadan örneği sıfırlayabilirsiniz.

## İnsan onayı hangi sürüm için geçerli?

Çeviri durumu metnin güncelliğini, inceleme kaydı insan kararını anlatır. İki bilgi de filtrelenebilmeli. Kilit, kaynak değişikliğini gizlememeli.

Arşivde Missing, Stale, Identical ve Translated durumları var. İnceleme katmanında None, Draft, MachineDraft, HumanReviewed, Locked, NeedsContext ve NeedsNativeRewrite bulunuyor.

Örnekteki “İncelemede” ayrı bir iş kuyruğu önerisidir. Eski dosyaları değiştirmeden önce bunu görünüm filtresi olarak sunun. P0 sürümünde mevcut yedi değeri koruyun.

| Olay | Sonuç | Kullanıcıya gösterilecek bilgi |
| --- | --- | --- |
| Metin düzenlendi | Draft veya boşsa None | Önceki onay geçmişte kalır. Yeniden onay için güncel kaynak gerekir. |
| Makine önerisi alındı | MachineDraft | Kaynak, sağlayıcı ve değişiklik farkı görünür. Otomatik kayıt veya onay yok. |
| Kaynak değişti | Stale ve yeniden inceleme | Eski ve yeni kaynağı göster. Kilit varsa açıkça çözülene kadar yazmayı engelle. |
| Onayla ve ilerle | HumanReviewed | Boş veya biçimi bozuk metni reddet. Onaylayan kişiyi ve iki metnin sürümünü yaz. |
| Kilidi aç | Ayrı, izlenebilir komut | Sürüm değiştiyse Draft’a dön. Değişmediyse son geçerli incelemeyi koru. |

> **Örnek karar**<br>
> “Reach the watchtower” kaynağına “northern” eklendiğinde dil bilgisi kusursuz bir çeviri bile yanlış yön tarif edebilir. Metni “Kuzey gözetleme kulesine ulaş” olarak güncelleyip yeniden inceleyin.

## Bir satırın kimliği oturumdan uzun yaşar

Bir hedef değiştiğinde ekranda aynı anahtar görünebilir. Yanlış arşive yazmayı önlemek için dosyada saklanan kimlik ile açık oturumun sürümünü ayrı taşıyın.

### Önerilen kimlik sözleşmesi

```
EntryId    = (TargetId, Namespace, Key, KeyMetadata)
CellId     = (EntryId, Culture)
EditGuard  = (SessionGeneration, SourceRevision, LocalRevision)
Review     = (CellId, SourceRevision, TranslationRevision, State, Reviewer)
```

### Yazma yetkisi nerede denetlenir?

Paneldeki tüm komutlar tek bir düzenleme servisine gider. Bu servis güncel oturumda kimliği yeniden çözer. Hedef kültürün kayıtlı bir yabancı dil olduğunu, kilidi ve beklenen sürümü kontrol eder. Ardından FEELocalizationSession üzerinden FLocTextHelper güncellenir.

| Sınır | Kural | Hata davranışı |
| --- | --- | --- |
| Kimlik | Proje içinde kalıcı hedef kimliği kullanın. KeyMetadata alanlarını anahtar sırasına göre standartlaştırın. | Aynı Namespace ve Key birden çok kayda uyuyorsa seçim isteyin. Sessiz birleştirme yapmayın. |
| Sürüm | Kaynağı ve çeviriyi ayrı sürümleyin. Metin içindeki anlamlı boşluk ve satır sonlarını koruyun. | Eski sonucu uygulamadan kapatın. Yeni satır sürümü için doğrulama planlayın. |
| Sahiplik | Manifest Gather’a aittir. Kaynak değişikliği ilgili varlıkta veya kodda yapılır. İnceleme bilgisi ayrı JSON dosyasındadır. | Yerel dil, bilinmeyen kültür veya oturuma ait olmayan giriş için arşiv yazımını reddedin. |

### Mevcut inceleme dosyasını taşımak

`<Target>.review.json` bugün Namespace,Key@Culture metnini kullanıyor. Eski kimlikleri bölmek yerine mevcut arşivden olası eski anahtarları üretin. Bire bir eşleşenleri şema sürümü 2 olan kayıt dizisine taşıyın. Yorumu, inceleyeni ve kaynak anlık görüntüsünü koruyun.

> **Geçişin kabul ölçütü**<br>
> Önce özgün dosyanın yedeği alınır. Belirsiz ve eşleşmeyen kayıtlar ayrı raporlanır. Bozuk JSON, boş bir dosyayla ezilemez. İkinci çalıştırma aynı kayıtları üretmeli ve yeni fark oluşturmamalı.

## Kayıt yarıda kalırsa ne olur?

Hedef değiştirme, sekme kapatma, yeniden yükleme ve dosyaya yazan işlemler aynı geçiş denetiminden geçer. Kullanıcı başarısız bir kayıttan sonra da çalışmasına erişebilmelidir.

Tamponu oku → Farkı çıkar → Ön kontrol → Yaz ve doğrula → Yeniden aç

**1. Tüm değişiklikleri birleştir**<br>
Yazılan son karakteri Enter beklemeden taslakta tutun. Etkin metin girişi tamamlandıktan sonra çeviri, yorum ve durum farklarını son başarılı kayıtla karşılaştırın. Geri alınan değişiklikler listeden düşsün.

**2. Yeni hedefi adaya yükle**<br>
Manifest, arşivler ve inceleme dosyası okunmadan mevcut oturumu bırakmayın. Okuma hatasında eski seçim korunur. Başarıda oturum numarasını artırın ve eski iş, seçim, doğrulama ve geri alma başvurularını temizleyin.

**3. Yazmadan önce dosyaları doğrula**<br>
Başlangıçtaki dosya sürümlerini yeniden kontrol edin. Kaynak kontrolü etkinse değişecek dosyaları yazmaya açın ve yeni dosyaların ekleme durumunu izleyin. Dışarıdan gelen değişikliği kullanıcıya birleşim farkıyla gösterin.

**4. Geri dönülebilir kayıt hazırla**<br>
Arşivleri ve inceleme dosyasını geçici alana yazın. Yeniden okuyarak doğrulayın. Özgün yolları, yedekleri, beklenen sürümleri ve tamamlanan adımları bir işlem günlüğünde tutun. Her dosyayı aynı disk üzerinde güvenli şekilde değiştirin.

**5. Kesintiden kurtul**<br>
Tüm dosyalar beklenen sürümle açılırsa işlemi tamamlayın. Hata varsa geri yükleyin. Başka bir işlem bir dosyayı değiştirmişse otomatik geri yazmayı durdurun. Yedek, çalışma kopyası ve günlük konumunu gösterin.

> **Kritik senaryo • İkinci dosyada yazma hatası**<br>
> Arşiv değişti, inceleme JSON’u yazılamadı. Arşiv önceki sürümüne dönmeli, düzenlemeler bellekte kalmalı ve Kaydet etkin olmalı. Geri yükleme de başarısızsa yeni yazmaları durdurup kurtarma ekranını açın.

### Kullanıcıya gösterilecek hata

“Game kaydedilemedi. İnceleme dosyası salt okunur. Önceki arşiv korundu ve 3 değişiklik bekliyor.” Eylemler dosya konumunu açma, yeniden deneme ve taslak kopyası alma olmalı.

## Aynı metni aynı kurallarla denetlemek

Editör, sözde yerelleştirme, dış sağlayıcı ve otomasyon aynı ayrıştırıcıyı kullanmalı. Her bulgu satır kimliği, dil, kural, önem derecesi, sürüm ve metin aralığı taşımalı.

### Biçim hatalarını anlamdan ayırmak

| Örnek girdi | Beklenen sonuç | Karar ve gerekçe |
| --- | --- | --- |
| “Press {Key} to climb” → “Tırmanmak için tuşa bas” | {Key} eksik. Kaynağın ilgili kısmını vurgula. | Hata. Onayı durdurun. İmlece eklemeyi kullanıcı seçsin. |
| “{A} / {A}” → “{A}” | Aynı adlı iki belirteçten biri kayıp. | Hata. Her belirtecin türünü ve tekrar sayısını karşılaştırın. |
| “%s • %03d” → “%d • %s” | Sıra, tür ve biçim değişmiş. %% sabit yüzde işaretidir. | Hata. Yalnızca biçim sisteminin izin verdiği sıralamayı kabul edin. |
| “`<b>Map</>`” → “`</>Harita<b>`” | Açılış ve kapanış sayısı eşit olsa da ağaç bozuk. | Hata. UE zengin metin kapanışını, iç içe etiketleri ve korunan nitelikleri denetleyin. |
| “{Count}\|plural(…)” | Hedef dile göre çoğul dallarını örnek sayılarla biçimlendir. | Eksik argüman veya geçersiz FText kalıbı hata. Her dilde aynı dal sayısını zorunlu tutmayın. |
| “moon shard” → “ay taşı” | Sözlükte tercih edilen terim “ay parçası”. | Uyarı. Ekleri ve proje etiketlerini göz önünde bulundurun. Otomatik değiştirmeyin. |

### Sözlüğü proje ölçeğinde çalıştırmak

UEFLocalizationGlossary varlıklarını hedef, kültür ve kapsam etiketine göre dizinleyin. Varlık değişince yalnızca ilgili dizini yenileyin. Tercih edilen, çevrilmemesi gereken ve yasak terimleri ayırın. “Ay” sözcüğü “kayıt” içinde eşleşmemeli.

> **Düzeltme politikası**<br>
> Kenardaki boşluk bile anlamlı olabilir. Toplu düzeltmeden önce farkı gösterin ve önceki sürümle yeniden karşılaştırın. Her düzeltme geri alınabilmeli. Kilitli, güncel olmayan veya yoruma açık metinler insan incelemesine gitmeli.

## Karakter sayısı ekrana sığmayı garanti eder mi?

Taşmayı değerlendirmek için kullanılan yazı tipi, ölçek, satır sınırı ve gerçek alan gerekir. Örnekteki dağ sahnesi bu kontrolün nasıl işletilebileceğini gösterir.

UIExpansion kuralı Slate açıkken Regular 10 ile ölçüyor. Çeviri genişliği kaynağın 1,6 katını geçer ve fark 40 pikseli aşarsa uyarı üretiyor.

Önerilen profilde widget yolu, font, alan genişliği, DPI, sarma, satır sayısı ve örnek değerler tutulur. Profil bulunamazsa sonuç “ölçülmedi” olarak işaretlenir.

| Profil | Deneme | Kabul ölçütü |
| --- | --- | --- |
| Görev HUD’u | Dar ve geniş görünüm. Count için 0, 1, 12 ve 99999. Latin genişletme ve aşırı uzatma. | Gerçek widget iki satırla sınırlıysa üçüncü satırın kırpılması bulgu üretir. Sayı ve hedef görünür kalır. |
| Arapça ve CJK | Karışık yönlü rakam, kısayol, noktalama, gerçek Arapça ve CJK örnekleri. | Glif eksikliği, birleşim ve satır kırılımı gerçek fontta denetlenir. RTL denemesi anadili incelemesini tamamlar. |
| Altyazı | Konuşmacı, süre, ses dili ve önceki/sonraki replikle tekrar oynatma. | Okuma hızı proje eşiğini geçerse uyar. Aynı metni söyleyen iki farklı konuşmacıyı varlık ve replik kimliğiyle ayır. |

### Kaynağa doğru gitmek

Open Usage için tüm kullanım noktalarını gösterin. Dosya satırını veya varlığı kullanıcı seçince açın. Konuşma eşlemesini başlık metnine bağlamayın. İlgili satırları önden yüklerken oyun iş parçacığında eşzamanlı varlık taraması yapmayın.

> **Doğrulama sınırı**<br>
> HTML’deki altı deneme modu hızlı görsel kontrol içindir. Paketli oyunda Slate veya UMG yazı biçimlendirmesi, güvenli ekran alanı ve platform fontlarıyla alınan sonuç yayın kararına esas olmalı.

## Gather’dan yayın kararına

Hedef oluşturma, toplama, dışa aktarma, içe aktarma ve derleme aynı rapor biçimini kullanmalı. Sonuçta hedef, diller, değişen dosyalar, işlem durumu ve günlük yolu yer almalı.

### Kurulum ve kaynak toplama

Hedef yoksa kaynak dil, yabancı diller ve tarama yolları için öneri üretin. Var olan kültür listesini koruyup eklenecekleri gösterin. Önce Gather sonra Compile sonucunu ayrı doğrulayın. Derleme başarısızsa kurulum tamamlandı mesajı göstermeyin.

**1. Çalışma kopyasını hazırla**<br>
Kaydedilmemiş değişiklikleri çözün. Eski manifesti ve arşivleri iş dizinine kopyalayın. Proje sürümüyle uyumlu commandlet ayarlarında yazma hedefini bu dizine yönlendirin. İzolasyon doğrulanamıyorsa önizlemeyi devre dışı bırakın.

**2. Farkı incele ve uygula**<br>
Yeni, kaldırılan ve kaynağı değişen kayıtları kimlikle karşılaştırın. Bir dosya okunamazsa karşılaştırma durur. Kullanıcı değişikliği kabul ederse kayıt bölümündeki yazma protokolünü uygulayın. Kaldırılan yorumları izlenebilir bir arşivde tutun.

### PO dönüşünde üç sürümü karşılaştırmak

| Dışa aktarım / yerel / gelen | Karar |
| --- | --- |
| A / A / B | Kaynak güncelse ve kilit yoksa B’yi taslak olarak öner. |
| A / B / A veya A / B / B | B’yi koru. İçeriği değişmemiş satırı yeniden yazma. |
| A / B / C | Çakışmayı göster. Yerel, gelen veya elle birleştirilmiş değeri insan seçer. |
| Taban kaydı yok veya kaynak farklı | Otomatik eşleme yapma. Kaynağı ve eski dışa aktarımı incelemeye gönder. |

### Başarı mesajı ne zaman gösterilir?

Dolu bir satırın başka bir dolu metinle değiştirilmesi de bir değişikliktir. Her dil için eklenen, düzenlenen, atlanan ve çakışan kayıt sayılarını raporlayın. PO dışa aktarım sonucunu ve beklenen dosyaları doğrulayın. CSV yalnızca bağlam paketidir.

> **Yayın kuralı • önerilen başlangıç ayarı**<br>
> Kapsamdaki zorunlu dillerde açık hata, eksik veya eski metin, onaysız taslak ve kaydedilmemiş değişiklik sayısı sıfır olmalı. Compile başarılı olunca LocRes çıktısını doğrulayın ve RefreshLiveResources çağırın. Geliştirme önizlemesine ayrı izin verin.

## Sağlayıcı isteği gönderilmeden önce

İlk öneriyi proje içindeki onaylı çevirilerden üretin. Dış servis gerektiren işlemler için içerik, kapsam ve tahmini maliyet kullanıcıya önceden gösterilmeli.

Yerel bellek → Seçim → Veri önizleme → Taslak denetimi → İnsan onayı

### Çeviri belleği ve terim seçimi

Yalnızca güncel ve insan onaylı metinleri dil çifti, proje ve bağlamla birlikte dizinleyin. Aynı kaynak farklı anlamlara gelebilir. Birden çok aday varsa kaynak konumunu ve kullanılan terimleri gösterin. Bulanık eşleşmeleri doğrudan arşive yazmayın.

### Sağlayıcıya giden isteği küçültmek

| Alan | Önerilen varsayılan | İşlem kuralı |
| --- | --- | --- |
| İçerik | Kaynak, dil çifti, istek içi geçici kimlik | Yerel anahtarı istemci eşler. Tam dosya yolu, oyuncu verisi ve inceleme notları dışarı çıkmaz. |
| Bağlam | Onaylı kısa not, ilgili terimler, sınır ve korunan belirteçler | Gönderilecek alanları önizletin. Gizli proje içeriği için gönderimi kapatın. |
| Maliyet | Sağlayıcı, satır ve karakter sayısı, varsa ücret tahmini | Tahmin yoksa “bilinmiyor” gösterin. Kullanıcı açıkça başlatmadan ağa çıkmayın. |
| Güvenilirlik | İptal edilebilir sınırlı gruplar | Zaman aşımı ve geçici hataları ayırın. Ücretli çağrıları yinelerken çift işlem riskini önleyin. |
| Kimlik bilgisi | Kullanıcıya ait güvenli depo | Anahtarı proje ayarına, sürüm kontrolüne veya günlük dosyasına yazmayın. |

### Yalnızca geçerli yanıtı uygula

IEELocTranslationProvider için mevcut eşzamanlı sözleşmeyi koruyan bir uyarlayıcı ekleyin. Yanıt kimliği, dil, oturum, kaynak ve yerel sürüm eşleşmeli. Kilidi ve belirteçleri tekrar denetleyin. Hatalı satırları gerekçesiyle ayırın. Geçerli yanıtları MachineDraft olarak hazırlayın.

> **HTML örneğinde deneyin**<br>
> İşlemler menüsünde Eksiklere taslak öner ile başlatın. Farkları tek tek seçin. Öneriler dosyaya gömülü örnek çevirilerdir. Uygulama hiçbir sağlayıcıya istek göndermez.

## Paneli adım adım ayırmak

Mevcut ExtendedLocalizationWorkbench sekmesini ve arşiv katmanını koruyun. Önce komutları merkezileştirin, sonra paneli bağımsız test edilebilir görünümlere ayırın.

### Önerilen sorumluluk dağılımı

| Bileşen | Görev | Sahip olmaması gereken veri |
| --- | --- | --- |
| WorkbenchController | Seçim, komut yetkisi, dil, oturum ve geçiş kararları. FUICommandList ile kısayolları yönetir. | Dosyaya yazma ayrıntıları veya widget ömrüne bağlı model verisi. |
| SSplitter + SListView | Sol filtreler, sanallaştırılmış liste, yeniden boyutlanabilir sağ panel. Görünen satırları üretir. | Kaydedilmemiş hücre metninin tek kopyası. |
| Çeviri paneli | SMultiLineEditableTextBox ile yazma, bağlam, karşılaştırma, yorum ve geçmiş sekmeleri. | Doğrudan FLocTextHelper yazma yetkisi. |
| Doğrulama servisi | Değişen hücreyi denetler. Bulguyu kimlik ve sürümle yollar. Aynı kuralları CI da kullanır. | Oturumdan uzun yaşayan satır nesnesi veya ham widget işaretçisi. |
| İşlem servisi | Kayıt, PO, Gather ve Compile işlemlerini hedef başına sıraya alır. İptal ve günlük sağlar. | Ekrana özel sıralama, arama veya satır seçimleri. |

### Etkileşim ve erişilebilirlik

İlk masaüstü hedefi 1440 × 900. Sol alan yaklaşık 210 piksel, editör yaklaşık %31 genişliğinde. Dar pencerede filtreleri çekmeceye taşıyın. Durumu simge ve metinle anlatın. Sekme sırasını, odak halkasını, yüksek DPI ve IME ile kompozisyonu test edin.

### Filtreleme ve arka plan işleri

Dil ve durum filtrelerini çevrilmiş başlık yerine sabit kimliklerle tutun. F7 sonucuna giderken gerekli dili seçin, gizleyen filtreleri geçici kaldırın ve geriye dönüş sağlayın. Arka planda değişmez metin kopyaları kullanın. Slate ile UObject erişimini oyun iş parçacığına geri taşıyın.

> **Ölçüm hedefi • henüz ölçülmedi**<br>
> 50 bin kaynak ve 8 dil içeren sabit bir test projesinde sıcak arama için p95 ≤ 150 ms, seçimden ilk metin görünümüne p95 ≤ 100 ms hedefleyin. Referans donanımı, UE sürümünü ve ısınma koşullarını sonuçla birlikte kaydedin.

## İlk sürüm için çıkış ölçütleri

Her aşama kendi başına kullanılabilir olmalı. İlk çalışma paketini kayıt göstergesi, hedef değişimi, kilit ve bu davranışları sabitleyen otomasyonla sınırlayın.

**1. P0 • Veri güvenliği**<br>
Önce mevcut Save ve OpenTarget yolları için başarısız testleri yazın. Ortak değişiklik izleme ve yazma denetimi ekleyin. Ardından aday oturum, şema geçişi ve kurtarılabilir kaydı devreye alın. Aşağıdaki ilk dört test geçmeden ilerlemeyin.

**2. P1 • Çeviri masası ve yayın**<br>
Üç panelli Slate görünümünü, ortak belirteç ayrıştırıcısını, terim dizinini ve hata listesi yönlendirmesini teslim edin. Gather ve PO farkını izole ortamda doğrulayın. Yayın denetimi editör ve CI için eş sonuç üretmeli.

**3. P2 • Oyun içi doğrulama ve öneriler**<br>
Widget profili ve gerçek dil örneklerini ekleyin. Onaylı çeviri belleğini önce yerel çalıştırın. Sağlayıcı entegrasyonunu kullanıcı izni, bütçe, gizlilik ve iptal testlerinden sonra etkinleştirin.

### Önerilen Unreal Automation testleri

| Kimlik | Senaryo | Geçme koşulu |
| --- | --- | --- |
| L01 | Yalnızca not veya inceleme değiştir. | Gösterge güncellenir. Yeniden açınca veri aynıdır. Manifest ve arşiv farkı yoktur. |
| L02 | Enter’a basmadan hedef değiştir. Geçersiz hedef de dene. | İptalde son karakter korunur. Açılamayan hedef eski oturumu bozmaz. |
| L03 | Kilitli satırı toplu onaya, düzeltmeye ve içe aktarmaya dahil et. | Kilit ve metin değişmez. Açık kilit kaldırma komutu dışında hiçbir yazma kabul edilmez. |
| L04 | İkinci dosya yazımında hata üret. Eski doğrulama sonucu döndür. | Kaydet geri alınır veya kurtarmaya geçer. Eski sonuç yeni hedefe dokunmaz. |
| L05 | PO’da yalnızca dolu bir çeviriyi değiştir. | Toplam dolu satır aynı olsa bile bir düzenleme raporlanır. |
| L06 | Biçimi bozuk metni editörde ve CI’da denetle. | Kural kimliği, kültür, önem ve hata sayısı eşleşir. Yayın engellenir. |
| L07 | Sağlayıcı yanıtından önce metni düzenle veya isteği iptal et. | Yanıt elenir. Kullanıcının metni korunur. Gizli içerik günlüğe girmez. |

> **Test verisi**<br>
> İki hedefte aynı anahtarı, farklı KeyMetadata değerlerini, salt okunur dosyayı ve tr, de, ar dillerini kapsayan geçici bir proje kullanın. CI çıktısına sürüm, kural kimliği, kültür ve sayı ekleyin.

## Kodda nereden başlanır?

Satır bağlantıları ElderDeveloper/UnrealExtendedFramework deposunun 20c61db sürümüne sabitlenmiştir. Özel depoyu görüntülemek için GitHub erişimi gerekir.

- [Sekme ve editör girişi • EELocalizationWorkbenchFeature.cpp 41–48](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/EELocalizationWorkbenchFeature.cpp#L41-L48)
- [Enter ile uygulama • UI/SEELocalizationWorkbenchPanel.cpp 94–105](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/UI/SEELocalizationWorkbenchPanel.cpp#L94-L105)
- [Kaydet düğmesi ve iki dosya • UI/SEELocalizationWorkbenchPanel.cpp 798–815](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/UI/SEELocalizationWorkbenchPanel.cpp#L798-L815)
- [Toplu inceleme • UI/SEELocalizationWorkbenchPanel.cpp 948–959](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/UI/SEELocalizationWorkbenchPanel.cpp#L948-L959)
- [PO, derleme ve yenileme • UI/SEELocalizationWorkbenchPanel.cpp 1013–1073](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/UI/SEELocalizationWorkbenchPanel.cpp#L1013-L1073)
- [Gather ve fark hesabı • UI/SEELocalizationWorkbenchPanel.cpp 1120–1196](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/UI/SEELocalizationWorkbenchPanel.cpp#L1120-L1196)
- [Makine taslağı akışı • UI/SEELocalizationWorkbenchPanel.cpp 1199–1327](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/UI/SEELocalizationWorkbenchPanel.cpp#L1199-L1327)
- [Hedefin yeniden açılması • UI/SEELocalizationWorkbenchPanel.cpp 1564–1592](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/UI/SEELocalizationWorkbenchPanel.cpp#L1564-L1592)
- [İlk kurulum ve derleme • UI/SEELocalizationWorkbenchPanel.cpp 1809–1818](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/UI/SEELocalizationWorkbenchPanel.cpp#L1809-L1818)
- [Tekil düzenleme ve durum • UI/SEELocalizationWorkbenchPanel.cpp 1918–1975](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/UI/SEELocalizationWorkbenchPanel.cpp#L1918-L1975)
- [Arşiv güncelleme ve kayıt • Model/EELocalizationSession.cpp 188–242](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Model/EELocalizationSession.cpp#L188-L242)
- [İnceleme ve kimlik • Review/EELocReviewStore.h 9–57](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Review/EELocReviewStore.h#L9-L57)
- [JSON okuma ve yazma • Review/EELocReviewStore.cpp 38–142](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Review/EELocReviewStore.cpp#L38-L142)
- [Commandlet ve CSV • Pipeline/EELocPipeline.cpp 43–132](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Pipeline/EELocPipeline.cpp#L43-L132)
- [Belirteç ve genişlik • Validation/EELocalizationValidator.cpp 15–202](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Validation/EELocalizationValidator.cpp#L15-L202)
- [Sözde yerelleştirme • Pseudo/EELocPseudo.cpp 36–76](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Pseudo/EELocPseudo.cpp#L36-L76)
- [Altyazı ve varlık bağlamı • Context/EELocalizationContextProviders.cpp 45–193](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Context/EELocalizationContextProviders.cpp#L45-L193)
- [Terim eşleştirme • Glossary/EEGlossaryValidation.cpp 13–79](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Glossary/EEGlossaryValidation.cpp#L13-L79)
- [İstek ve sağlayıcı sözleşmesi • Providers/EELocTranslationProvider.h 9–55](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/20c61db042bbd0d8a9066956689fa86be7927935/UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Providers/EELocTranslationProvider.h#L9-L55)

> **Prototip ile Unreal arasındaki sınır**<br>
> HTML, arama, dil karşılaştırma, taslak, kaydetme, geri alma, CSV indirme ve JSON metin alışverişini tarayıcıda çalıştırır. JSON yalnızca örneğin kendi biçimidir. Gerçek PO, Gather, LocRes derlemesi, kaynak kontrolü ve sağlayıcı bağlantısı üretim planına aittir.

### Kapsam

İnceleme editör modülünün Localization diziniyle sınırlıdır. Mevcut çalışma zamanı çeviri tablosu ve proje dosyaları değiştirilmedi. Performans ve kabul eşikleri öneridir. Unreal Engine derlemesi veya cihaz testi yapılmadı.
