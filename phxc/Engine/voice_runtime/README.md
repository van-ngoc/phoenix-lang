# Voix Phoenix sous Linux

Le moteur ne dépend plus de Python. Les six modules Engine appellent la commande
`phx-voice`. Le lanceur shell prépare un dossier privé et vérifie le succès du
programme compilé, car la VM embarquée ne transmet pas le retour de main au shell.

- `phx_voice.phx` traite les commandes, orchestre Whisper → Ollama → Piper et contrôle la conversation.
- `turns.phx` gère le réveil, la détection de parole, les délais et l'interruption.
- `requirements.phx` vérifie les commandes et fichiers nécessaires à chaque mode.
- `test_voice.phx` couvre les transitions et, en mode intégration, les moteurs réels.
- `models.mjs` exécute Silero et openWakeWord via ONNX Runtime. `audio.mjs` gère les flux PCM, les files audio, la lecture interruptible et le SDK LiveKit. Pipecat a été remplacé par l'inférence Silero directe.

## Compilation et installation

Depuis la racine du dépôt, avec phxc 2.3.0, Make, Node.js 22 ou supérieur et npm.

```sh
make -C phxc/Engine/voice_runtime check
make -C phxc/Engine/voice_runtime install
export PATH="$HOME/.local/bin:$PATH"
```

Le préfixe par défaut est `$HOME/.local`. L'installation facultative du moteur
est séparée de celle des modules .phx par install.sh. Les commandes suivantes
doivent se trouver dans PATH selon le mode choisi.

| Mode | Dépendances |
|---|---|
| dsp | FFmpeg avec filtre passe-haut à deux pôles |
| whisper | FFmpeg et whisper-cli de whisper.cpp, testé avec v1.7.6 |
| piper | FFmpeg et binaire natif Piper, testé avec la version Linux 2023.11.14-2 |
| vad, wake | FFmpeg, Node.js et modèles ONNX |
| local | Tous les précédents, arecord, aplay, curl, jq et serveur Ollama |
| livekit | Même chaîne, avec le SDK LiveKit à la place des périphériques ALSA |

Les modèles et exécutables tiers ne sont pas inclus. Sélectionner des modèles
compatibles et vérifier leur licence. Exemple de configuration à adapter au
répertoire local des modèles.

```sh
models="$HOME/.local/share/phx-voice"
export PHX_WHISPER="$models/ggml-tiny.bin" PHX_LANG=fr
export PHX_PIPER="$models/fr_FR-siwis-medium.onnx"
export PHX_SILERO="$models/silero_vad.onnx"
export PHX_MEL="$models/melspectrogram.onnx"
export PHX_EMBED="$models/embedding_model.onnx"
export PHX_WAKE="$models/hey_jarvis_v0.1.onnx"
export PHX_LLM=llama3.2:3b
```

Whisper utilise un fichier GGML. Piper attend le fichier de configuration
`$PHX_PIPER.json` ou celui désigné par `PHX_PIPER_CONFIG`. Si l'ancien Piper
refuse les phonèmes à plusieurs caractères, choisir une configuration compatible
avec la voix. Le test avec Siwis a utilisé une copie filtrée du JSON, ce qui
peut modifier la prononciation de certains phonèmes.

```sh
export PHX_PIPER_CONFIG="$models/siwis-legacy.json"
jq '.phoneme_id_map |= with_entries(select(.key|length==1))' "$PHX_PIPER.json" > "$PHX_PIPER_CONFIG"
```

Silero doit accepter input, state et sr, avec 64 échantillons de contexte et
512 nouveaux échantillons. Le classificateur openWakeWord utilise 16 vecteurs
de 96 valeurs et les deux modèles de caractéristiques de la même version.

## Utilisation

| Module Phoenix | Commande | Entrée et résultat |
|---|---|---|
| Engine.Whisper.transcribe() | phx-voice whisper | PHX_INPUT vers stdout |
| Engine.Piper.speakToFile() | phx-voice piper | PHX_TEXT vers PHX_OUTPUT |
| Engine.DSP.highPass() | phx-voice dsp | PHX_INPUT vers PHX_OUTPUT, PHX_HZ de 1 à 7999, 80 par défaut |
| Engine.WakeWord.detect() | phx-voice wake | PHX_INPUT vers temps et score toutes les 80 ms |
| Engine.Silero.detect() | phx-voice vad | PHX_INPUT vers temps et score toutes les 32 ms |
| Engine.Voice.local() | phx-voice local | Micro et sortie ALSA par défaut |
| Engine.Voice.livekit() | phx-voice livekit | Piste du participant et publication dans la salle |

Utiliser des WAV PCM16 mono à 16 kHz. La sortie est remplacée.

```sh
export PHX_TEXT="Bonjour Phoenix, ceci est un test de reconnaissance vocale."
export PHX_OUTPUT=/tmp/phoenix-phrase.wav
phx-voice piper
export PHX_INPUT="$PHX_OUTPUT" PHX_OUTPUT=/tmp/phoenix-filtre.wav
phx-voice whisper
phxc examples/voice_file.phx -o /tmp/voice-file
/tmp/voice-file
```

Pour tester tous les modèles avec une phrase française sans micro ni serveur,
exécuter `make -C phxc/Engine/voice_runtime sdk integration`. Le test WebRTC crée
et vide une source locale. Il n'ouvre aucune salle.

## Conversation

Lancer Ollama avec le modèle choisi, puis `phx-voice local`. Dire « Hey Jarvis »,
marquer une pause et parler dans les cinq secondes. Après 512 ms de silence
ou environ 30 secondes, la transcription est envoyée à PHX_OLLAMA
(par défaut http://127.0.0.1:11434/api/generate). Les échanges sont indépendants.
Pendant la réponse, 96 ms de parole interrompent la tâche et la lecture.
Le chargement de Whisper et Piper à chaque tour ajoute de la latence.
Utiliser un casque car le mode local ne supprime pas l'écho.

Pour WebRTC, définir LIVEKIT_URL, LIVEKIT_TOKEN et PHX_PARTICIPANT dans
l'environnement et lancer `phx-voice livekit`. Utiliser une salle privée avec
un jeton autorisant publication et abonnement. Le moteur écoute la première
piste audio du participant indiqué et publie la réponse dans la salle.
Garder les jetons hors du dépôt. Arrêter avec Ctrl+C.
