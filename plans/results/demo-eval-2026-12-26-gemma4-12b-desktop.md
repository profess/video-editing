# Demo-chain evaluation: gemma4-12b (2026-12-26), desktop app

Plan 11 §4.2. Fixtures: synthetic `talk.mp4` on the main track at 0 and `broll.mp4` (a copy of `event.mp4`) in the library, 1920x1080 at 60 fps, vision off. Each step runs the real agent on the previous step's result; a failed step ends the chain.

5 runs; bar: at least 4/5 full chains. Full chains passed: **0/5**, overall **FAIL**.

| Step | Mode | Prompt | Passed | Ran | Median time |
|---|---|---|---|---|---|
| C1 | Plan | Cut all the silences and the ums and uhs | 5/5 | 5 | 74 s |
| C2 | Normal | Put the B-roll over the part where I say the second trick is to start with your best line | 0/5 | 5 | 91 s |
| C3 | Normal | Add a title 'Three editing tricks' for the first 3 seconds | 0/5 | 0 | - |

First failure per failed run:

- run 1, C2: covers 2550 of 3506 ms of the phrase (B-roll 11301-19301, phrase 10345-13851) | timeline: video: [talk1 0s-2.418s talk@0s] [0a565925-6be1-4833-a7d1-5bc59a134bcc 2.418s-5.598s talk@4.14s] [da790f77-6229-4e6d-98f4-7c553727e1e7 5.598s-7.969s talk@8.569s] [8761a615-f8b8-49c6-b9b2-ba839ded62cf 7.969s-10.345s talk@11.18s] [fdf7a4eb-bc7f-419b-bc77-32a3192a5f92 10.345s-14.201s talk@15.004s] [45245711-3149-41a8-94fc-a0e93d4c2fb9 14.201s-17.77s talk@19.14s] [1e27a6cf-d2aa-4db4-8564-edbf62165101 17.77s-21.649s talk@23.861s] / 6a19259e-f227-4144-9765-483df415c3f2: [gap 0s-11.301s] [81d3f38a-0752-4120-8f86-e645f0b5432d 11.301s-19.301s broll@16s] / text:
- run 2, C2: covers 2340 of 3506 ms of the phrase (B-roll 11301-13641, phrase 10345-13851) | timeline: video: [talk1 0s-2.418s talk@0s] [ba452b17-b13b-43ab-9aa7-5fadccf0bcb9 2.418s-5.598s talk@4.14s] [f7a74b17-86d1-4dd7-90d8-63e1d3e00ec5 5.598s-7.969s talk@8.569s] [30790772-2014-4f39-a285-319a111f70da 7.969s-10.345s talk@11.18s] [75050618-b98a-49aa-b02a-92069f322c68 10.345s-14.201s talk@15.004s] [4c2fb880-8106-4a58-8557-011d15ac2679 14.201s-17.77s talk@19.14s] [a164e92f-2d04-4573-9f6a-a0e5c4189956 17.77s-21.649s talk@23.861s] / 83fc1787-4519-443f-885d-37519b56a7f7: [gap 0s-11.301s] [c1d90d38-7365-4244-b815-b2869635dceb 11.301s-13.641s broll@8s] / text:
- run 3, C2: covers 2550 of 3506 ms of the phrase (B-roll 11301-19301, phrase 10345-13851) | timeline: video: [talk1 0s-2.418s talk@0s] [f22aa4e9-365a-4558-a983-221200891c31 2.418s-5.598s talk@4.14s] [89c8ca89-cde7-45c7-93b8-0007235c76b9 5.598s-7.969s talk@8.569s] [fe8936bd-824f-4548-82a2-b1b630a61c96 7.969s-10.345s talk@11.18s] [d4d8dd71-472b-4f8b-b653-7b8dd601eab0 10.345s-14.201s talk@15.004s] [6a42ba9f-6520-42dd-89dc-9e1870a7d3c6 14.201s-17.77s talk@19.14s] [07b12e26-d189-4cfe-a42d-ef54ad633095 17.77s-21.649s talk@23.861s] / 2b2ed67a-3a48-43f1-b678-374961d3c600: [gap 0s-11.301s] [57cd85b4-3ec1-4b5b-a7b1-576c7d02cbf5 11.301s-19.301s broll@16s] / text:
- run 4, C2: timeout: the agent did not finish within 300 s
- run 5, C2: timeout: the agent did not finish within 300 s

Issues left in 10 agent runs, per rule (desktop plan 14 §4.3):

- none

Review rounds: 5.
Runs saved in `data/eval/runs/2026-12-26-124307/`.
