#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
out=$(mktemp -d ../../../tmp/night.XXXXXXXX)
export TMPDIR="$(realpath "$out")"
echo "$TMPDIR"
cp *.h Alignment.cpp Reference.cpp Coverage.cpp spectral_fixture.cpp spectral.py "$out/"
cd "$out"
# Only this private build allows bursts longer than the product limit.
sed -i 's/maxFrames=32/maxFrames=48/' Reference.h
sed -i 's/Noise::fromProfile(iso,coeff)/Noise::fromProfile(iso,coeff,double(shutter)\/(mm<=35?4:8))/' BurstFixture.h
sed -i 's/void run(int seed/void run(int n,int seed/;s/t,iso,12,raw/t,iso,n,raw/; /int main(int argc/,$d' spectral_fixture.cpp
cat >>spectral_fixture.cpp <<'CPP'
int main(int argc,char** argv){
    if(argc!=3) return 1;
    int n=std::stoi(argv[1]),t=std::stoi(argv[2]);
    for(int seed:{0,1,10,11}) for(int mm:{14,23,35,85,170,230,460})
        for(int iso:{100,1600,6400,12800}){
            if((t==4 && mm>35) || (t==32 && mm<85) || (n==32 && mm<85)) continue;
            run(n,seed,mm,t,iso,seed<2?0:5);
        }
}
CPP
sed -i 's/np.arange(12)/np.arange(len(raw))/g;s/12\*(50/n*(50/;s/reshape(12,/reshape(n,/g;s/quality,iso,orig/quality,iso,orig/;s/data\[:,0\],iso,orig/data[:,0],iso*t\/(4 if mm<=35 else 8),orig/; /    w=csv.writer/i\    n=int(sys.argv.pop(1))
/                out=orig/i\                if name not in ("base","combined"):continue' spectral.py
g++ -O3 -Wall -Wextra -Werror -std=c++20 spectral_fixture.cpp Alignment.cpp Reference.cpp Coverage.cpp -o gen
trial(){
    ./gen "$1" "$2" >"$1-$2.bin"
    uv run --no-project python spectral.py "$1" "$1-$2.bin" >"$1-$2.csv"
    rm "$1-$2.bin"
}
pids=()
for plan in 6-4 12-8 12-16 16-16 23-16 32-16 44-32 16-8;do
    trial "${plan%-*}" "${plan#*-}" & pids+=($!)
done
for p in "${pids[@]}"; do wait "$p"; done
wc -l *.csv
