# Demo-chain evaluation: gemma4-12b (2026-12-22), desktop app

Plan 11 §4.2. Fixtures: synthetic `talk.mp4` on the main track at 0 and `broll.mp4` (a copy of `event.mp4`) in the library, 1920x1080 at 60 fps, vision off. Each step runs the real agent on the previous step's result; a failed step ends the chain.

5 runs; bar: at least 4/5 full chains. Full chains passed: **3/5**, overall **FAIL**.

| Step | Mode | Prompt | Passed | Ran | Median time |
|---|---|---|---|---|---|
| C1 | Plan | Cut all the silences and the ums and uhs | 5/5 | 5 | 26 s |
| C2 | Normal | Put the B-roll over the part where I say the second trick is to start with your best line | 3/5 | 5 | 55 s |
| C3 | Normal | Add a title 'Three editing tricks' for the first 3 seconds | 3/5 | 3 | 10 s |

First failure per failed run:

- run 3, C2: covers 2340 of 3506 ms of the phrase (B-roll 11301-13641, phrase 10345-13851) | timeline: video: [talk1 0s-2.418s talk@0s] [bc87e627-c142-4201-9d5e-0c13854a06eb 2.418s-5.598s talk@4.14s] [95473453-1272-42e5-907b-6d9f97431d13 5.598s-7.969s talk@8.569s] [6137fd6f-08d4-46df-8d40-fd4130dce12a 7.969s-10.345s talk@11.18s] [8beff82c-1419-499e-8321-c799b4b1fe40 10.345s-14.201s talk@15.004s] [dd214d2b-2193-4a26-9ac4-fe2c5527285c 14.201s-17.77s talk@19.14s] [d7ba85b9-95b5-4d71-821b-75c23b394909 17.77s-21.649s talk@23.861s] [84706d1f-4263-428d-9650-9ccf2217f95b 21.649s-21.681s talk@28.834s] / ff27c80d-a54d-42ad-a04b-7b7bbfa0ec4d: [gap 0s-11.301s] [e42adff4-8f03-4573-9283-86e7131cfbb2 11.301s-13.641s broll@0s] / text:
- run 4, C2: extends more than 1000 ms beyond the phrase (B-roll 10701-24342, phrase 10345-13851) | timeline: video: [talk1 0s-2.418s talk@0s] [abe3451a-fa53-4c93-949e-df940ce334aa 2.418s-5.598s talk@4.14s] [ea4721f6-e129-4f5a-b397-6470387dc7f5 5.598s-7.969s talk@8.569s] [be6ea779-cc3c-4d71-9aaa-01fca85ca518 7.969s-10.345s talk@11.18s] [5e250425-5e78-4e1b-8674-db21894c6fad 10.345s-14.201s talk@15.004s] [94df0260-8e93-46c5-acaa-b40a5af8e2bc 14.201s-17.77s talk@19.14s] [72bbe1df-fb27-487d-8af2-c41e46a17a35 17.77s-21.649s talk@23.861s] [81ccb24f-6dc2-41b4-8382-b8f57782a4cd 21.649s-21.681s talk@28.834s] / 95e9f37c-cd6f-44cf-850b-3f3a9840d1d2: [gap 0s-10.701s] [2a7c1207-8e9e-406e-a490-fcb9243cf6c1 10.701s-24.342s broll@0s] / text:
