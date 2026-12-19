FROM python:3.13-slim
WORKDIR /app
COPY server.py .
RUN mkdir /reports && chown nobody /reports
USER nobody
VOLUME /reports
EXPOSE 8080
CMD ["python", "server.py", "--host", "0.0.0.0", "--folder", "/reports", "--behind-proxy"]
