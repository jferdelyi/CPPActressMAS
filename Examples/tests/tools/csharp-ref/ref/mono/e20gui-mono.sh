#!/usr/bin/env bash
# Runs INSIDE ubuntu:24.04 (podman, --network=host), started by "csharp-ref.sh WORKDIR e20guimono". Installs Mono
# (container only), compiles E20 MasMobileGui without WinForms with mcs: the original MobileAgent.cs, StaticAgent.cs and
# MasSetup.cs unchanged, and ref/E20/MasMobileGui.Console/Program.cs (the text box of the form on the console), against
# the SHIPPED ActressMas.dll of MasMobileGui/bin/Release. Then the shipped MyServerConsole.exe on :5000, Container2 and
# Container3, then Container1 (the original readme: 2 and 3 before 1). One assembly for the three containers: the type
# of the agent that moves is found in each of them. The reference clone is never written.
set -u
export DEBIAN_FRONTEND=noninteractive TERM=dumb
RUN="${RUN:?RUN}"; L="/w/logs/e20guimono-$RUN"; M="/w/e20gui-mono/$RUN"
apt-get update -qq >/dev/null && apt-get install -y -qq --no-install-recommends mono-runtime mono-mcs libmono-system4.0-cil \
  libmono-system-core4.0-cil libmono-microsoft-csharp4.0-cil libmono-system-configuration4.0-cil libmono-system-xml4.0-cil \
  >/dev/null 2>&1 || { echo "apt install failed"; exit 1; }
echo "## $(mono --version | head -1)"
echo "## mcs $(mcs --version)"
E="/w/ActressMas/ActressMAS v3.1/Source Code and Examples/Examples/E20 Mobile Examples"
G="$E/MasMobileGui"
mkdir -p "$M/server" "$M/gui"
cp -R "$E/MyServerConsole/bin/Release/." "$M/server/"
cp "$G/bin/Release/ActressMas.dll" "$G/bin/Release/ActressMas.dll.config" "$M/gui/"
mcs -nologo -out:"$M/gui/MasMobileGui.Console.exe" -r:"$M/gui/ActressMas.dll" -r:System.Core -r:Microsoft.CSharp \
  /w/ref/E20/MasMobileGui.Console/Program.cs "$G/MobileAgent.cs" "$G/StaticAgent.cs" "$G/MasSetup.cs" \
  || { echo "mcs failed"; exit 1; }
md5sum "$M/gui/MasMobileGui.Console.exe" "$M/gui/ActressMas.dll" "$M/server/MyServerConsole.exe" "$M/server/ActressMas.dll" | sed "s|$M/||"

# The server waits for ENTER: stdin stays open for 60 s, then the server stops.
cd "$M/server" && { (sleep 60; echo) | timeout 70 mono MyServerConsole.exe > "$L/server.txt" 2>&1; } &
sleep 3
# "Connect" in each container, "Run MAS" 10 s later, then each process stops after its time (csharp-ref.sh e20gui).
# The containers connect one after the other, as by hand: the server writes its list of containers without a lock, and
# two registrations at the same time may lose one (the itinerary of the agent then misses a container).
cd "$M/gui"
for n in 2 3; do timeout 40 mono MasMobileGui.Console.exe 127.0.0.1 5000 Container$n 10000 24 > "$L/c$n.txt" 2>&1 & sleep 2; done
sleep 2
timeout 36 mono MasMobileGui.Console.exe 127.0.0.1 5000 Container1 10000 20 > "$L/c1.txt" 2>&1 &
wait
echo "mono side done"
