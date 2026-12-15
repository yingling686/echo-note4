use std::io::BufRead;
use zectrix_sdk::{Device, Event, ImageFormat, KeyAction, OpenOptions};
#[tokio::main]
async fn main() -> Result<(), Box<dyn std::error::Error>> {
    let device = Device::open(OpenOptions {
        target: Some(std::env::args().nth(1).ok_or("missing target")?),
        client_name: Some("Echo Note".into()),
    })
    .await?;
    let (tx, mut rx) = tokio::sync::mpsc::channel(1);
    std::thread::spawn(move || {
        for path in std::io::stdin().lock().lines().map_while(Result::ok) {
            if path.is_empty() || tx.blocking_send(path).is_err() {
                break;
            }
        }
    });
    println!("ready");
    loop {
        tokio::select! {
            path = rx.recv() => {
                let Some(path) = path else {break};
                let data = std::fs::read(path)?;
                if let Err(err) = device.show_with_format(&data, ImageFormat::Gray16).await {
                    eprintln!("display: {err:?}");
                    break;
                }
                println!("shown");
            }
            event = device.next_event() => match event? {
                Some(Event::Key{key,action:KeyAction::Short}) => println!("{key:?}"),
                Some(Event::Key{key,action:KeyAction::Long}) => println!("Long{key:?}"),
                Some(Event::Disconnected{reason}) => { if format!("{reason:?}")=="DeviceExit" {println!("paused");} break }, None => break,
                _ => ()
            }
        }
    }
    device.close().await?;
    Ok(())
}
