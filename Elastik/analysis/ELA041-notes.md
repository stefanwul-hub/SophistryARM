# ELA041 — clients partagés des mappings et changement de fichier pendant la lecture

31 décembre 2026. Référence : Elastik 1.5.2.3 i386, SHA‑256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

ELA041 raccorde les deux clients du mapping au cache natif d’ELA040. Les voix directes prennent le client courant du mapping à chaque appel, y compris après un changement de fichier. La chaîne classique utilise maintenant ces clients créés par la sélection du mapping, au lieu de créer une autre paire uniquement pour son test de relecture. Aucun AU installable n’est disponible.

## Protocole original

[OriginalMappingFileClients](../src/OriginalMappingFileClients.h) porte la partie clients de `0x14b252` et la préparation `0x14ad4e`. Le remplacement conserve temporairement l’ancien fichier, observe son appartenance au cache, décrémente son usage si nécessaire, libère les deux clients puis **observe de nouveau** cette appartenance avant de demander la fermeture. Le nouveau fichier incrémente son usage avant les deux acquisitions. Réassigner le même objet fichier passe aussi par cette libération/réacquisition. La branche sans contexte de cache conserve son traitement original par références seules ; l’adaptateur natif fournit toujours un contexte vivant.

La préparation utilise la fréquence originale tronquée en entier comme demande immédiate et **100,0 secondes** pour chacun des arguments `before/after`. Une boucle normale prépare seulement le premier client. Une boucle traversant la fin du fichier prépare le premier pour la portion terminale et le second pour la portion initiale. La longueur terminale demandée reste `frames - first + 1`, selon les instructions d’origine. Des bornes égales produisent le diagnostic, sans préparation. Repasser à une boucle normale ne réinitialise pas implicitement l’ancienne demande du second client.

`MappingSampleBinding` appelle désormais un service optionnel `prepare_clients` après le remplacement du fichier et le calcul des bornes, avant de mémoriser les nouveaux indices inclusifs. `set_loop_degrees` reprend le recalcul `0x14af3e` sans remplacer le fichier. Les anciens services sans ce rappel restent compatibles ; leurs 114 séquences ELA034 sont rejouées sur x86‑64.

## Registre natif et propriété

[MappingFileRuntime](../src/MappingFileRuntime.h) connecte ce protocole aux vrais clients d’ELA040. `SampleClientRegistry` partage un conteneur par identité native du fichier ouvert. Deux mappings du même fichier ouvert partagent donc un cache ; deux ouvertures distinctes du même chemin gardent deux caches, comme deux objets `GNSoundFile` distincts. Les entrées faibles ne retiennent pas les fichiers inutilisés et sont nettoyées lors des résolutions.

Chaque enregistrement possède le fichier ouvert, le conteneur et son client. Le mapping possède sa paire ; les voix consultent le client principal sans conserver une ancienne paire après un remplacement. Les métadonnées et le lecteur d’une ouverture restent stables tant qu’elle est attachée. Un changement de source utilise une autre ouverture. Les opérations du registre, du mapping et des voix sont sérialisées par l’appelant sur le thread propriétaire. Le remplissage peut venir d’un worker : il partage le verrou du cache avec la lecture.

Les services d’appartenance au cache, d’usage et de fermeture sont explicites. Le test WAVE et la chaîne classique utilisent des snapshots encodés possédés ; leurs descripteurs de lecture physique ont déjà été fermés à l’ouverture. Ils n’émulent pas la fermeture destructive d’un lecteur GN. **Les effets de cette fermeture sur des alias du même objet GN restent une frontière hôte.** Les tests de changement audio utilisent des ouvertures distinctes. Les références GN/autorelease, le registre de threads et le scheduler macOS ne sont pas portés par cette liaison.

Les callbacks natifs doivent signaler les échecs de `replace`/`adjust` à leur hôte ; le banc invalide immédiatement son résultat en cas d’échec. La validation d’une source invalide et des services de cache incomplets précède la libération d’une paire existante. Les allocations restent sous le contrat de succès documenté en ELA040.

## Voix déjà actives

Le getter original `0x14a466` cache le client lorsque le mapping attend un rendu. `0x1532f8` retourne alors sans toucher au tampon ni faire avancer le curseur, le départ différé ou les enveloppes. Le runtime conserve ce comportement, également quand le mapping n’a plus de fichier. Les appels natifs de déclenchement et de relâchement demandent un client disponible.

Un changement de fichier fournit immédiatement les nouvelles données et le nouveau nombre de trames au lecteur de chunks, sans redéclencher la voix. Les anciennes bornes de la voix demeurent jusqu’au point de mise à jour de la boucle prévu par l’original. Si un fichier plus court laisse le curseur d’une boucle normale au-delà de sa nouvelle fin, le lecteur renvoie le remplissage de zéros original jusqu’à ce point. La validation du renderer accepte maintenant ce curseur ancien dans les bornes de la voix ; les calculs PCM, gains et enveloppes ne changent pas.

Une boucle traversant la fin du fichier peut, après raccourcissement, garder un début ou un curseur hors du nouveau fichier et produire un compte de lecture négatif dans l’original. Le banc arrête l’exécution avant cet accès dangereux. **Le natif refuse ce domaine avec `InvalidVoice`, avant d’écrire le tampon.** Ces raccourcissements ne sont pas inclus dans les rendus comparés ; un contrôle natif vérifie le refus. Les boucles traversantes sont comparées pour les remplacements de même longueur et les allongements. Ce jalon ne prétend pas couvrir tous les changements à chaud des autres processeurs.

## Vérification

| Série | Résultat par configuration |
| --- | --- |
| Remplacement, préparation et getter d’attente i386 | 60 séquences, 1 840 transitions, 9 347 événements, 215 792 octets normalisés concordants |
| Vrais renderers/chunks i386 pendant les changements de fichier | 38 séquences, 222 appels de rendu, 38 remplacements, 780 appels de fournisseur, 248 714 octets concordants |
| Propriété et partage sur WAVE physiques | 31 contrôles, dont 64 remplissages dans un worker pendant 64 blocs de voix |
| Worker classique → WAVE → notification → mapping → clients → voix | 15 rendus non vides et 12 relectures, 335 835 octets conformes aux empreintes i386 ELA032 |

Les quatre séries sont vérifiées sur Linux x86‑64/GCC, Linux ARM64/Zig sous QEMU et x86‑64 ASan+UBSan. Deux contrôles du banc de politique rejettent les services manquants. Le test de voix inclut 32 lectures avec remplissage au-delà de la fin et six appels bloqués par l’attente ou l’absence de client. Les états des voix, les rampes et les gardes des tampons sont comparés, pas seulement le PCM.

Le comparateur de politique exécute `0x14b252`, `0x14ad4e` et `0x14a466` avec les getters de fichier/métadonnées originaux. Contexte/appartenance/usages, références, fabrique/libération de clients, fermeture, demandes et diagnostic sont liés. Le comparateur de voix exécute les vrais renderers/chunks/bornes i386 ; la sélection du fichier et son fournisseur PCM numérique sont des frontières. Son côté natif utilise le vrai registre, les clients et le refill. Il ne prétend pas exécuter tout le cache i386 dans ce même test.

La chaîne classique prend les clients effectivement acquis par le mapping recréé après scan. Elle vérifie deux clients / quatre enregistrements actifs et effectue la relecture pendant leur durée de vie. Le contrôle d’usage passe par les services du runtime, sans double comptage. Le worker, les notifications, l’écriture et le scan restent raccordés. Aucun DSP i386 n’est réexécuté dans ce rejeu classique : les empreintes sont celles d’ELA032. Le cas vide garde l’exclusion fondée sur le refus du vrai lecteur WAVE, établi en ELA037.

La régression ELA022 réexécute l’i386 sur x86‑64 : 52 séquences, 260 blocs, 458 096 octets audio et 767 lectures originales concordants. Les 114 séquences / 705 transitions / 274 884 octets de sélection ELA034 repassent aussi en rejeu x86‑64. ASan+UBSan ne prouvent pas l’absence générale de courses ; aucune mutation concurrente du registre ou du mapping n’est autorisée dans ce protocole.

[Vérification consolidée](../evidence/ELA041/verification.json) · [Commandes de compilation](../evidence/ELA041/build-commands.json). Quatre objets Mach‑O ARM64 compilent, avec en-têtes `MH_OBJECT` vérifiés ; aucun exécutable macOS ni AU n’est lié ou exécuté. L’[archive d’analyse](ELA041-original-mapping-clients-decompiled.zip) contient C/ASM/audit des 17 fonctions sélectionnées. Un getter sans FDE est ajouté : **765 fonctions analysées**, distinct du nombre de fonctions portées et de l’achèvement du plugin.

## Reproduction

Depuis `Elastik`, avec Python 3 et un compilateur C++17 :

```sh
python3 scripts/build_planar_sum_probe.py --kind mapping-file-clients --output work/MappingFileClientProbe
python3 scripts/replay_saved_mapping_file_clients.py evidence/ELA041/mapping-file-clients-host.json work/MappingFileClientProbe --platform local --output work/mapping-clients.json
python3 scripts/build_planar_sum_probe.py --kind mapping-voice --output work/MappingVoiceProbe
python3 scripts/replay_saved_mapping_voice.py evidence/ELA041/mapping-voice-host.json work/MappingVoiceProbe --platform local --output work/mapping-voice.json
python3 scripts/build_planar_sum_probe.py --kind mapping-file-runtime --output work/MappingFileRuntimeProbe
python3 scripts/verify_mapping_file_runtime.py work/MappingFileRuntimeProbe --platform local --output work/mapping-runtime.json
python3 scripts/build_planar_sum_probe.py --kind mapped-classic-render --output work/MappedClassicRenderProbe
python3 scripts/replay_saved_classic_sample_render.py evidence/ELA032/classic-render-host.json work/MappedClassicRenderProbe --skip-empty --platform local --output work/mapped-classic.json
```

Ces replays utilisent seulement la bibliothèque standard de Python et les fixtures synthétiques publiques. Les contrôles WAVE travaillent dans leur dossier temporaire propre. Pour réexécuter l’i386, fournir l’image épinglée en privé, installer `requirements-probe.txt` et employer `compare_original_mapping_file_clients.py` ou `compare_original_mapping_voice.py`.

Suite : registre et ordonnancement des workers, livraison par une vraie boucle principale macOS et fermeture des lecteurs hôtes, banques réelles, processeurs restants et AU. Les sélecteurs 0/1/4/5, dont le défaut 4, et leurs changements de paramètres restent à terminer. Aucun rappel de projet Logic/Live n’est validé.
