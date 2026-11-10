module.exports = {
  testEnvironment: 'node',
  roots: ['<rootDir>/src'],
  transform: {
    '^.+\\.tsx?$': [
      'ts-jest',
      {
        diagnostics: { ignoreCodes: [151002] },
        tsconfig: {
          target: 'ES2020',
          module: 'node16',
          moduleResolution: 'node16',
          jsx: 'react-jsx',
          strict: true,
          skipLibCheck: true,
          esModuleInterop: true,
          types: ['jest', 'node'],
          baseUrl: '.',
          paths: {
            'react-native': [
              '<rootDir>/node_modules/react-native/types_generated/index.d.ts',
            ],
          },
        },
      },
    ],
  },
};
