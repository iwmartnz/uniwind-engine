module.exports = {
    dependency: {
        platforms: {
            ios: {
                podspecPath: './UniwindEngine.podspec',
            },
            android: {
                sourceDir: './android',
                packageImportPath: 'import com.uniwind.engine.NativeInsetsObserver;',
            },
        },
    },
}
