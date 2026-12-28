#!/usr/bin/env bash
set -e
export JAVA_HOME=/usr/lib/jvm/java-21-openjdk
unset ANDROID_SDK_ROOT
export ANDROID_HOME=$HOME/Android/Sdk
export PATH=$JAVA_HOME/bin:$ANDROID_HOME/cmdline-tools/latest/bin:$ANDROID_HOME/platform-tools:$PATH

cd ~/Проекты/raya_prime_dev/mobile
cp -f index.html manifest.json sw.js version.json app*.css app*.js www/
npx cap sync android
cd android
./gradlew assembleDebug --max-workers=3
cp -f app/build/outputs/apk/debug/app-debug.apk ~/Проекты/raya_prime_dev/mobile/raya_prime.apk
echo "✔ ГОТОВО! Файл собран: ~/Проекты/raya_prime_dev/mobile/raya_prime.apk"
