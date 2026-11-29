# Decoder smoke tests

Run on a machine with the .NET 10 SDK:

```sh
dotnet run --project android/kraken/tests/KytyKrakenDecoder.Tests.csproj -c Release
```

The current fixtures verify one raw/memcpy entropy-array decode and an explicit
TANS unsupported result. They are smoke tests, not broad compatibility tests
against arbitrary PS5 FPKGs. Real block fixtures and Android device tests are
still required before claiming broader title support.
