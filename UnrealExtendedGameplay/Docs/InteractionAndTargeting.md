# Etkileşim ve hedef kilidi

## Ekran ve tuş atamaları

`UEGInteractionSystemComponent.InputSlots` içinde her girdi etiketini bir Input Action ile eşleştir. HUD'da `GetPrompts` listesindeki her satırın `InputTag` değerini ve etkin IMC'yi `GetSlotInputPrompt` düğümüne ver. [Framework tuş gösterimi](../../UnrealExtendedFramework/Docs/InputAndAudio.md#oyun-ekranında-etkin-tuşu-gösterme) oyuncunun uygulanmış tuşlarını kullanır. Hedefin simgesini ve basılı tutma ilerlemesini tuş simgesinden ayrı çiz.

`CanOwnerInteract` değerini sunucuda da hesapla. Oyuncu etkileşim iznini yitirdiğinde bileşen çalışan görevleri ilerletmeden önce iptal eder. Kontrolcü değiştiğinde eski işlemler, odak, bekleyen yanıtlar ve girdi bağlantıları temizlenir.

## Hedef değiştirme

1. Hedefe `UEGTargetingTargetComponent` ekle. Tarama ve görüş kanallarında hedefin algılandığını doğrula.
2. Oyuncunun Pawn nesnesindeki `UEGTargetingComponent` üzerinde `EnableDisableTargeting` çağır.
3. Yatay girişin değerini `TargetActorWithAxisInput` düğümüne ver. Eksen bırakıldığında da **0** gönder. Enhanced Input kullanırken `Completed` ve `Canceled` olaylarını bu sıfırlamaya bağla.
4. Ekranda mevcut hedefin sağında veya solunda kalan uygun adaylardan en yakını seçilir. Aynı yönde basılı tutmak hedefleri art arda atlatmaz. Uygun aday yoksa kilit korunur.

## UE 5.6 ve 5.8 kontrol listesi

Aşağıdaki testler Gameplay etkin bir projede çalışır. Her iki sürümde de editör derlemesini, otomasyonu ve gerçek oyuncu senaryosunu ayrı kontrol et.

| Otomasyon testi | Editörde ek kontrol |
|---|---|
| `UnrealExtendedGameplay.Targeting.SwitchAndRelease` | İki yerel oyuncu ve üç hedef kullan. Bir hedefi duvar arkasına al. Kilit bırakılırken menünün kamera engeli korunmalı. |
| `UnrealExtendedGameplay.InteractionSystem.Regression` | İki istemcili sunucuda üç saniyelik tutmanın son karesinde izni kaldır. Tamamlanma olayı gelmemeli. İkinci oyuncu aynı hedefi kullanabilmeli. |
| `UnrealExtendedGameplay.Placement.InputLifetime` | Onay bildiriminde iptal et. Aktör oluşmamalı. Ardından harita değiştir ve yalnız oturumun eklediği bağlamın kaldırıldığını doğrula. |
| `UnrealExtendedGameplay.Chess.InputLifetime` | Masayı ağ gecikmesi altında kaldır. Kamera, bakış ve hareket geri gelmeli. Önceden açık proje eşlemeleri korunmalı. |
| `UnrealExtendedGameplay.SoftCollision.World` | İtiş bildiriminde sistemi kapat. Hem RPC hem de MoveData yolunda bekleyen itişin yeniden gönderilmediğini denetle. |
| `UnrealExtendedGameplay.Animation.Melee.ValidationAndReentrancy` | Silahı çıkar veya soket adını boz. Yalnız hatalı şekil devre dışı kalmalı. İç içe pencere açan bir dinleyici kalıcı tarama başlatmamalı. |
