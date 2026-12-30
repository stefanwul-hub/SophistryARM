# ELA039 — notifications et livraison du rendu au mapping

30 décembre 2026. Référence : Elastik 1.5.2.3 i386, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

ELA039 remplace la livraison directe simulée de `renderingReady` dans le banc d’intégration par un centre de notifications natif. Le renderer s’exécute dans un vrai thread de travail, son résultat est écrit dans le cache, puis la notification est mise en file. Le thread propriétaire la délivre ensuite au mapping, qui se désinscrit et ouvre le résultat. Les DSP et la politique de sélection du mapping restent inchangés.

## Mécanisme original et port natif

Le mapping utilise son centre de thread (`0x6d8fe`) pour s’inscrire à `renderingReady`, avec lui-même comme filtre d’émetteur. La fin de travail `0x7b216` passe par le centre distribué (`0x6ee22`). La distribution parcourt les centres des threads du processus ; un appel depuis un worker demande aussi le réveil de la boucle principale Carbon.

[OriginalNotifications](../src/OriginalNotifications.h) porte les opérations centrales : inscription `0x6e30e`, retrait `0x6e4ce`, publication locale `0x6e00a`, livraison `0x6db0a`, vidage de file `0x6dea4`, recherche d’observateurs `0x6e740`, prédicat de file `0x6e800` et diffusion `0x6ea52`. Les wrappers ordinaires et distribués fournissent par défaut **WhenIdle = 1 et masque de fusion = 3**. L’inscription ne déduplique pas les observateurs.

Le port possède les noms UTF‑16 et accepte des identités natives de largeur pointeur. Des propriétaires `shared_ptr` optionnels maintiennent l’émetteur et les données de notification en vie ; sans propriétaire fourni, l’appelant garantit leur durée de vie. Les observateurs restent des identités non retenues, comme dans l’enregistrement original. La validité des objets et l’appel de leur gestionnaire sont des services hôtes explicites ; ils ne constituent pas un port du runtime de références/autorelease GN.

L’inscription, le retrait et la livraison appartiennent au thread propriétaire. Un worker peut poster en mode WhenIdle pendant le vidage. Des mutex protègent les enregistrements et la file ; aucun rappel de réception ne s’exécute sous ces verrous. Le prédicat de validité est non mutateur. Le rappel peut s’inscrire, se désinscrire, poster ou vider une file de manière réentrante.

## Comportements conservés

La livraison parcourt **la liste vivante en sens inverse**. Elle ne prend pas un snapshot des observateurs. Un observateur invalide est retiré avec toutes ses inscriptions. Un émetteur invalide arrête la livraison de cette notification avec un diagnostic. Retirer un observateur placé plus tôt pendant un rappel peut déplacer l’observateur courant et provoquer un second appel ; les tests reproduisent ce comportement original.

Un nom de retrait nul enlève toutes les inscriptions de l’observateur, même si l’appel fournit un filtre d’émetteur. Avec un nom présent, le filtre d’émetteur s’applique. Les noms vides et les chaînes de même contenu dans des objets distincts restent comparés comme des valeurs.

Une publication valide n’est mise en file que si le centre possède au moins un observateur, sans exiger qu’il corresponde déjà au nom. Un observateur ajouté avant le vidage peut donc recevoir un message antérieur. En WhenIdle, le bit 1 du masque active la fusion par nom ; le bit 2 y ajoute l’émetteur, mais ne fusionne rien à lui seul. Les anciens messages correspondants sont retirés, puis le dernier contenu est ajouté en fin de file. Le vidage consomme aussi les messages ajoutés par ses rappels.

Le mode local ASAP = 2 produit le diagnostic d’obsolescence et ne livre rien. Le mode Now = 3 livre immédiatement dans un centre ordinaire, mais le centre distribué le refuse sans demander de réveil. Pour les autres publications distribuées depuis un worker, un réveil est demandé même si aucun centre ne garde de message. Le choix du réveil et l’ordre de diffusion sont portés ; le registre de threads et le mécanisme de réveil de l’application restent des frontières hôtes.

## Vérification

| Vérification | Résultat par configuration |
| --- | --- |
| Vraie politique i386 locale/distribuée | 75 séquences, 1 092 transitions, 176 événements dont 103 livraisons, 314 734 octets concordants |
| Threads et propriété des données natifs | 14 contrôles, 2 304 messages de travail + 2 changements, 2 304 réveils et 2 304 libérations de payloads |
| Rendu classique dans un worker → notification en file → mapping → voix | 15 rendus non vides et 12 relectures, 335 835 octets conformes aux empreintes i386 d’ELA032 |

Ces trois séries passent sur Linux x86‑64/GCC, Linux ARM64/Zig sous QEMU et x86‑64 ASan+UBSan. Dix contrôles natifs supplémentaires rejettent des services, observateurs ou noms invalides avant d’inscrire ou de mettre un message en file.

La référence i386 exécute les vraies instructions de publication, fusion, parcours, désinscription, vidage et diffusion. Des trampolines ABI permettent aux rappels du banc de rappeler ces fonctions originales sans remplacer leur pile. Les tableaux/listes GN, allocation/références, égalité des chaînes, validité d’objets, gestionnaire d’observateur, mutex, registre de threads, horloge Carbon, création/publication d’événement et livraison des diagnostics sont liés explicitement. Les diagnostics sont comparés par catégorie et ordre, sans inventer une identité de centre dans leur texte console.

Le test de threads poste d’abord 256 messages avant le premier vidage, puis 2 048 pendant que le propriétaire vide la file. Il vérifie l’ordre FIFO, l’absence de perte dans ce scénario borné, le thread de réception, les identités supérieures à 32 bits, la conservation de l’émetteur et des données, leur libération, ainsi que la désinscription et l’envoi d’un changement depuis un rappel. Une condition variable sert au réveil du banc ; ce n’est pas une boucle d’application macOS. ASan+UBSan ne constituent pas une preuve générale d’absence de courses de données.

Le banc classique emploie un vrai worker joint comme barrière de test : les mutations du contrôleur restent sérialisées. Avant le pompage par le propriétaire, le mapping est encore en attente, aucun rappel n’a eu lieu et un message attend. Après pompage : un rappel `renderingReady`, une désinscription, un fichier actif et aucun diagnostic ni rappel sur le mauvais thread. Le cache et le mapping neufs d’ELA038 retrouvent aussi le résultat sans second rendu. Le DSP i386 n’est pas réexécuté dans ce rejeu ; ses empreintes viennent d’ELA032. Le cas vide reste exclu avec `--skip-empty`, pour le refus original du WAVE vide vérifié en ELA037.

[Rapports consolidés](../evidence/ELA039/verification.json) · [Preuves](../evidence/ELA039). L’objet Mach-O ARM64 `OriginalNotifications-arm64-macos.o` compile, avec en-tête `MH_OBJECT` vérifié. Aucun exécutable macOS ni AU n’est lié ou exécuté. L’[archive d’analyse](ELA039-original-notifications-decompiled.zip) contient les 24 fonctions sélectionnées avec C/ASM/audit, dont 22 nouvelles : **749 fonctions analysées**, distinct du nombre de fonctions portées et de l’achèvement du plugin.

## Reproduction

Depuis le dossier Elastik, avec Python 3 et un compilateur C++17 prenant en charge les threads :

```sh
python3 scripts/build_planar_sum_probe.py --kind notifications --output work/NotificationProbe
python3 scripts/replay_saved_notifications.py evidence/ELA039/notifications-host.json work/NotificationProbe --platform local --output work/notifications-replay.json
python3 scripts/build_planar_sum_probe.py --kind notification-threads --output work/NotificationThreadProbe
python3 scripts/verify_notification_threads.py work/NotificationThreadProbe --platform local --output work/notification-threads.json
python3 scripts/build_planar_sum_probe.py --kind notified-classic-render --output work/NotifiedClassicRenderProbe
python3 scripts/replay_saved_classic_sample_render.py evidence/ELA032/classic-render-host.json work/NotifiedClassicRenderProbe --skip-empty --platform local --output work/notified-classic-render.json
```

Ces replays utilisent uniquement la bibliothèque standard de Python et les références publiques synthétiques. Pour réexécuter l’i386, fournir l’original épinglé en privé à `reference/Elastik.i386`, installer `requirements-probe.txt` puis employer `scripts/compare_original_notifications.py`. Le comparateur accepte les sondes ARM64 et ASan+UBSan comme les précédents. Les options de compilation et l’empreinte de l’objet figurent dans `verification.json`.

La suite concerne les services natifs de fichiers/clients, le registre et l’ordonnancement des workers, l’adaptateur de boucle principale macOS, les banques réelles, les voix déjà actives, les autres processeurs et l’AU. **Aucun AU installable n’est disponible.**
