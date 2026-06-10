call D:\Others\Krita\env.bat
rmdir /s /q D:\Others\Krita\b_krita
mkdir D:\Others\Krita\b_krita
cd D:\Others\Krita\b_krita
cmake -S D:\Others\Krita\krita -G Ninja -DCMAKE_INSTALL_PREFIX=D:\Others\Krita\_install_app -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O2 -DNDEBUG" -DCMAKE_C_FLAGS_RELWITHDEBINFO="-O2 -DNDEBUG"
cmake --build . --target install
